// MultiChat para OBS: cria as docas do MultiChat sozinho.
// As docas carregam o site, então toda melhoria publicada chega sem baixar de novo.
// Nada sai do PC: logins e escolhas ficam guardados no navegador do próprio OBS.
#include <obs-module.h>
#include <obs-frontend-api.h>
#include <graphics/graphics.h>
#include <graphics/vec4.h>
#include <algorithm>
#include <util/platform.h>
#include <util/util.hpp>
#include <QAction>
#include <QRandomGenerator>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>
#include <QUrlQuery>
#include <QRegularExpression>
#include <QDesktopServices>
#include <QDockWidget>
#include <QMainWindow>
#include <QVBoxLayout>
#include <QWidget>
#include <QApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QSizeGrip>
#include <QPushButton>
#include <QWindow>
#include <QMouseEvent>
#include <memory>
#include <QTimer>
#include <QGuiApplication>
#include <QScreen>
#include <QDir>
#include <QFile>
#include <atomic>
#include <thread>
#include <windows.h>
#include <shellapi.h>
#include <urlmon.h>
#include <wininet.h>
#pragma comment(lib, "urlmon.lib")
#pragma comment(lib, "wininet.lib")
#include "browser-panel.hpp"
#include "plugin-support.h"

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE(PLUGIN_NAME, "pt-BR")

static const char *SITE = "https://multichat-ponte.onrender.com/";
static const char *DOCK_CHAT = "multichat-chat";
static const char *DOCK_CONFIG = "multichat-config";

static QCef *cef = nullptr;
static QWidget *boxChat = nullptr, *boxConfig = nullptr;

// ---- ponte entre a página de configurar e o OBS ----
// A página (dentro da doca) pede para colocar o chat na tela ou o contador na cena.
// Só aceita pedidos do próprio PC (127.0.0.1) e com a senha que o plugin passa só para a doca.
static QTcpServer *server = nullptr;
static QString token;
static std::string siteUrl, pluginJs;
// segurança: a chave do plugin só vai para páginas do próprio site (se a doca abrir outro site, ele não recebe)
static std::string onlySite(const std::string &js)
{
	if (js.empty())
		return js;
	QUrl s(QString::fromStdString(siteUrl));
	std::string origin = s.adjusted(QUrl::RemovePath | QUrl::RemoveQuery | QUrl::RemoveFragment).toString().toStdString();
	return "if(location.origin===\"" + origin + "\"){" + js + "}";
}

static const char *nameFor(const QString &kind)
{
	return kind == "contador" ? "MultiChat: contador" : "MultiChat: chat na tela";
}

// cria a fonte de navegador na cena aberta (ou só troca o link, se já existe)
// tamanho e lugar vêm da página (em % da tela da live), assim dá para mudar sem atualizar o plugin
static double pct(const QUrlQuery &q, const char *k, double def)
{
	bool ok = false;
	double v = q.queryItemValue(k).toDouble(&ok);
	return ok && v >= 0 && v <= 100 ? v : def;
}

static QString placeSource(const QString &kind, const QString &url, const QUrlQuery &q)
{
	const char *name = nameFor(kind);
	QByteArray u = url.toUtf8();
	obs_source_t *src = obs_get_source_by_name(name);
	if (src) {
		obs_data_t *st = obs_source_get_settings(src);
		if (strcmp(obs_data_get_string(st, "url"), u.constData()) != 0) {
			obs_data_set_string(st, "url", u.constData());
			obs_source_update(src, st);
		}
		obs_data_release(st);
		obs_source_release(src);
		return "updated";
	}
	obs_data_t *st = obs_data_create();
	obs_data_set_string(st, "url", u.constData());
	bool counter = kind == "contador";
	// tamanho pela resolução da live: chat no canto de baixo à esquerda, contador em cima à esquerda
	obs_video_info vi = {};
	obs_get_video_info(&vi);
	const int W = vi.base_width ? (int)vi.base_width : 1920, H = vi.base_height ? (int)vi.base_height : 1080;
	const int w = (int)(W * pct(q, "w", counter ? 22 : 30) / 100), h = (int)(H * pct(q, "h", counter ? 13 : 62) / 100);
	obs_data_set_int(st, "width", w);
	obs_data_set_int(st, "height", h);
	obs_data_set_bool(st, "reroute_audio", true); // som do chat não vaza na live
	src = obs_source_create("browser_source", name, st, nullptr);
	obs_data_release(st);
	if (!src)
		return "error";
	obs_source_t *cur = obs_frontend_get_current_scene();
	obs_scene_t *scene = cur ? obs_scene_from_source(cur) : nullptr;
	if (scene) {
		obs_sceneitem_t *item = obs_scene_add(scene, src);
		if (item) {
			vec2 pos = {(float)(W * pct(q, "x", 1.5) / 100), (float)(H * pct(q, "y", counter ? 3 : 35) / 100)};
			obs_sceneitem_set_pos(item, &pos);
			obs_sceneitem_select(item, true);
		} // já fica selecionada: é só arrastar e ajustar
	}
	if (cur)
		obs_source_release(cur);
	obs_source_release(src);
	return scene ? "created" : "error";
}


// liga/desliga o chat na tela e o contador na cena aberta (aba "Na tela" do plugin)
static obs_sceneitem_t *itemIn(obs_scene_t *scene, const char *name)
{
	return scene ? obs_scene_find_source(scene, name) : nullptr;
}

static QByteArray sceneState()
{
	obs_source_t *cur = obs_frontend_get_current_scene();
	obs_scene_t *scene = cur ? obs_scene_from_source(cur) : nullptr;
	QByteArray out = "{";
	const char *kinds[] = {"overlay", "contador"};
	for (int i = 0; i < 2; i++) {
		const char *name = nameFor(kinds[i]);
		obs_source_t *src = obs_get_source_by_name(name);
		obs_sceneitem_t *item = itemIn(scene, name);
		bool on = item && obs_sceneitem_visible(item);
		out += QByteArray(i ? "," : "") + "\"" + kinds[i] + "\":{\"exists\":" + (src ? "true" : "false") +
		       ",\"on\":" + (on ? "true" : "false");
		// onde está na tela (em % da tela da live), para o desenho da aba "Na tela"
		if (item && src) {
			obs_video_info vi = {};
			obs_get_video_info(&vi);
			double W = vi.base_width ? vi.base_width : 1920, H = vi.base_height ? vi.base_height : 1080;
			vec2 pos, sc;
			obs_sceneitem_get_pos(item, &pos);
			obs_sceneitem_get_scale(item, &sc);
			double w = obs_source_get_width(src) * sc.x, h = obs_source_get_height(src) * sc.y;
			if (obs_sceneitem_get_bounds_type(item) != OBS_BOUNDS_NONE) {
				vec2 b;
				obs_sceneitem_get_bounds(item, &b);
				w = b.x;
				h = b.y;
			}
			out += ",\"x\":" + QByteArray::number(pos.x / W * 100, 'f', 1) + ",\"y\":" +
			       QByteArray::number(pos.y / H * 100, 'f', 1) + ",\"w\":" + QByteArray::number(w / W * 100, 'f', 1) +
			       ",\"h\":" + QByteArray::number(h / H * 100, 'f', 1);
		}
		out += "}";
		if (src)
			obs_source_release(src);
	}
	if (cur)
		obs_source_release(cur);
	return out + "}";
}

static QString showSource(const QString &kind, bool on)
{
	const char *name = nameFor(kind);
	obs_source_t *src = obs_get_source_by_name(name);
	if (!src)
		return "missing";
	obs_source_t *cur = obs_frontend_get_current_scene();
	obs_scene_t *scene = cur ? obs_scene_from_source(cur) : nullptr;
	obs_sceneitem_t *item = itemIn(scene, name);
	if (!item && on && scene)
		item = obs_scene_add(scene, src); // está em outra cena: traz para a cena aberta
	if (item)
		obs_sceneitem_set_visible(item, on);
	if (cur)
		obs_source_release(cur);
	obs_source_release(src);
	return item ? "ok" : "error";
}

// põe a mesma fonte (não uma cópia: continua conectada) em todas as cenas, no mesmo lugar e tamanho.
// Molde: a cena aberta; se ela não tiver, a primeira cena que tiver. Cenas que já têm ficam como estão.
static QString allScenes(const QString &kind)
{
	const char *name = nameFor(kind);
	obs_source_t *src = obs_get_source_by_name(name);
	if (!src)
		return "missing";
	obs_frontend_source_list scenes = {};
	obs_frontend_get_scenes(&scenes);
	obs_source_t *cur = obs_frontend_get_current_scene();
	obs_sceneitem_t *model = itemIn(cur ? obs_scene_from_source(cur) : nullptr, name);
	for (size_t i = 0; !model && i < scenes.sources.num; i++)
		model = itemIn(obs_scene_from_source(scenes.sources.array[i]), name);
	obs_transform_info info = {};
	obs_sceneitem_crop crop = {};
	if (model) {
		obs_sceneitem_get_info2(model, &info);
		obs_sceneitem_get_crop(model, &crop);
	}
	int added = 0;
	for (size_t i = 0; i < scenes.sources.num; i++) {
		obs_scene_t *scene = obs_scene_from_source(scenes.sources.array[i]);
		if (!scene || itemIn(scene, name))
			continue;
		obs_sceneitem_t *item = obs_scene_add(scene, src);
		if (!item)
			continue;
		if (model) {
			obs_sceneitem_set_info2(item, &info);
			obs_sceneitem_set_crop(item, &crop);
		}
		added++;
	}
	if (cur)
		obs_source_release(cur);
	obs_frontend_source_list_free(&scenes);
	obs_source_release(src);
	return QString("ok:%1").arg(added);
}

static void reply(QTcpSocket *sock, int code, const QByteArray &body)
{
	QByteArray head = "HTTP/1.1 " + QByteArray::number(code) + (code == 200 ? " OK" : " Error") + "\r\n";
	head += "Content-Type: application/json\r\nAccess-Control-Allow-Origin: *\r\nCache-Control: no-store\r\n";
	head += "Content-Length: " + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n";
	sock->write(head + body);
	sock->disconnectFromHost();
}

// atualização automática: baixa o instalador novo em segundo plano e roda escondido quando o OBS fecha
static std::atomic<int> updCode{0}; // 0 idle, 1 downloading, 2 ready, 3 error
static QString updFile;
static std::thread updThread;
static const char *updNames[] = {"idle", "downloading", "ready", "error"};

static void startUpdate(const QString &link)
{
	int c = updCode;
	if (c == 1 || c == 2)
		return;
	updCode = 1;
	updFile = QDir::temp().filePath("MultiChat-Atualizacao.exe");
	std::wstring url = link.toStdWString(), file = QDir::toNativeSeparators(updFile).toStdWString();
	if (updThread.joinable())
		updThread.join();
	updThread = std::thread([url, file] {
		// download do próprio Windows (segue o redirecionamento do GitHub)
		DeleteUrlCacheEntryW(url.c_str());
		HRESULT hr = URLDownloadToFileW(nullptr, url.c_str(), file.c_str(), 0, nullptr);
		bool ok = SUCCEEDED(hr);
		if (ok) {
			QFile f(QString::fromStdWString(file));
			ok = f.open(QIODevice::ReadOnly) && f.size() > 100000 && f.read(2) == "MZ";
		}
		updCode = ok ? 2 : 3;
		obs_log(ok ? LOG_INFO : LOG_WARNING, ok ? "MultiChat: atualização baixada, instala quando o OBS fechar"
							: "MultiChat: não deu para baixar a atualização (0x%08lx)", (unsigned long)hr);
	});
}

// janela "um monitor" (mais abaixo): a página de configurar liga, trava e muda a transparência
static void setFloat(bool on);
static void floatLock(bool on);
static void floatAlpha(double a);
static QByteArray floatState();
static void floatLink(const QString &link);

// segurança: o instalador só pode vir deste endereço exato do GitHub do plugin (nada de "../" ou outro repositório)
static bool updateLinkOk(const QString &link)
{
	if (link.contains("..") || link.contains('%') || link.contains('\\'))
		return false;
	QUrl u(link, QUrl::StrictMode);
	static const QRegularExpression path(
		"^/Batista0333/multichat-obs-plugin/releases/(latest/download|download/v[0-9]+(\\.[0-9]+){1,3})/MultiChat-Instalador\\.exe$");
	return u.isValid() && u.scheme() == "https" && u.host() == "github.com" && u.port() == -1 && u.userInfo().isEmpty() &&
	       !u.hasQuery() && !u.hasFragment() && path.match(u.path()).hasMatch();
}
// segurança: fontes e a janela "um monitor" só abrem páginas do próprio site do MultiChat
static bool fromSite(const QString &link)
{
	QUrl u(link), s(QString::fromStdString(siteUrl));
	return u.isValid() && s.isValid() && (u.scheme() == "https" || u.scheme() == "http") && u.scheme() == s.scheme() &&
	       u.host() == s.host() && u.port() == s.port() && u.userInfo().isEmpty();
}

static void startServer()
{
	server = new QTcpServer();
	if (!server->listen(QHostAddress::LocalHost, 0)) {
		obs_log(LOG_WARNING, "MultiChat: não deu para abrir a ponte local");
		return;
	}
	quint64 a = QRandomGenerator::system()->generate64(), b = QRandomGenerator::system()->generate64();
	token = QString::number(a, 16) + QString::number(b, 16);
	QObject::connect(server, &QTcpServer::newConnection, [] {
		while (QTcpSocket *sock = server->nextPendingConnection()) {
			QObject::connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
			QObject::connect(sock, &QTcpSocket::readyRead, [sock] {
				QByteArray line = sock->readLine(8192);
				QList<QByteArray> p = line.split(' ');
				if (p.size() < 2 || p[0] != "GET")
					return reply(sock, 400, "{}");
				QUrl url(QString::fromUtf8(p[1]));
				QUrlQuery q(url);
				if (q.queryItemValue("t") != token)
					return reply(sock, 403, "{}");
				QString kind = q.queryItemValue("kind");
				QString link = q.queryItemValue("url", QUrl::FullyDecoded);
				// abrir no navegador padrão da pessoa (login da Twitch, links do chat)
				if (url.path() == "/open") {
					QUrl target(link);
					if (target.isValid() && (target.scheme() == "https" || target.scheme() == "http")) {
						QDesktopServices::openUrl(target);
						return reply(sock, 200, "{\"result\":\"opened\"}");
					}
					return reply(sock, 400, "{}");
				}
				// atualizar: só aceita o instalador do GitHub do plugin; sem url só responde o estado
				if (url.path() == "/update") {
					if (updateLinkOk(link))
						startUpdate(link);
					return reply(sock, 200, QByteArray("{\"result\":\"") + updNames[updCode.load()] + "\"}");
				}
				if (url.path() == "/place" && (kind == "overlay" || kind == "contador") && fromSite(link)) {
					QString r = placeSource(kind, link, q);
					return reply(sock, 200, "{\"result\":\"" + r.toUtf8() + "\"}");
				}
				if (url.path() == "/float") {
					if (q.hasQueryItem("link"))
						floatLink(q.queryItemValue("link", QUrl::FullyDecoded));
					if (q.hasQueryItem("on"))
						setFloat(q.queryItemValue("on") == "1");
					if (q.hasQueryItem("lock"))
						floatLock(q.queryItemValue("lock") == "1");
					if (q.hasQueryItem("alpha"))
						floatAlpha(q.queryItemValue("alpha").toDouble());
					return reply(sock, 200, floatState());
				}
				if (url.path() == "/state")
					return reply(sock, 200, sceneState());
				if (url.path() == "/show" && (kind == "overlay" || kind == "contador")) {
					QString r = showSource(kind, q.queryItemValue("on") == "1");
					return reply(sock, 200, "{\"result\":\"" + r.toUtf8() + "\"}");
				}
				if (url.path() == "/allscenes" && (kind == "overlay" || kind == "contador")) {
					QString r = allScenes(kind);
					return reply(sock, 200, "{\"result\":\"" + r.toUtf8() + "\"}");
				}
				reply(sock, 404, "{}");
			});
		}
	});
}

// ---- "Um monitor": chat numa janela por cima do jogo ----
// POR QUE ASSIM: é uma janela comum do Windows, sempre por cima. Ela NÃO entra no processo do jogo
// (como o overlay do Discord/Steam faz), então anti-cheat não tem o que acusar e antivírus não estranha.
// O chat é desenhado pelo mesmo navegador da fonte "Chat na tela" (fundo transparente de verdade),
// e a janela mostra só as mensagens: onde não tem nada, o clique passa direto para o jogo.
// O atalho usa o sistema de atalhos do próprio OBS (nada de "ler o teclado" por conta própria).
// Ela some das capturas (até de "Captura de tela inteira"), então não vai para a live.
// Limite: jogo em "Tela cheia" exclusiva fica por cima de tudo; precisa usar "Janela sem bordas".
#ifndef WDA_EXCLUDEFROMCAPTURE
#define WDA_EXCLUDEFROMCAPTURE 0x00000011
#endif
// textos no idioma do OBS: português, espanhol; o resto em inglês
static const char *T3(const char *pt, const char *en, const char *es)
{
	const char *l = obs_get_locale();
	if (l && !strncmp(l, "pt", 2))
		return pt;
	if (l && !strncmp(l, "es", 2))
		return es;
	return en;
}
#define TX_MENU_FLOAT T3("MultiChat: chat por cima do jogo (um monitor)", "MultiChat: chat over the game (one monitor)", "MultiChat: chat sobre el juego (un monitor)")
#define TX_MENU_LOCK T3("MultiChat: travar o chat por cima", "MultiChat: lock the chat overlay", "MultiChat: bloquear el chat superpuesto")
static QAction *floatAction = nullptr, *lockAction = nullptr;
static obs_hotkey_id hkFloat = OBS_INVALID_HOTKEY_ID, hkLock = OBS_INVALID_HOTKEY_ID;
static void toggleLock();

struct Floaty {
	HWND hwnd = nullptr;
	obs_source_t *src = nullptr;
	gs_texrender_t *tr = nullptr;
	gs_stagesurf_t *st = nullptr;
	int stw = 0, sth = 0;
	HDC dc = nullptr;
	HBITMAP bmp = nullptr;
	uint8_t *bits = nullptr;
	int bw = 0, bh = 0;
	bool locked = false, visible = false;
	double alpha = 0.95;
	QTimer *timer = nullptr;
};
static Floaty fl;
static const int BAR = 30, EDGE = 7, LOCKW = 130;

static int flW()
{
	RECT r;
	GetWindowRect(fl.hwnd, &r);
	return r.right - r.left;
}
static int flH()
{
	RECT r;
	GetWindowRect(fl.hwnd, &r);
	return r.bottom - r.top;
}
static std::string flUrl()
{
	config_t *cfg = obs_frontend_get_user_config();
	const char *link = cfg ? config_get_string(cfg, "MultiChat", "FloatLink") : nullptr;
	std::string u = link && *link ? link : siteUrl + "plugin.html";
	u += (u.find('?') == std::string::npos ? "?" : "&");
	return u + "plugin=1&flutuante=1";
}
// tamanho do navegador = área abaixo da barra
static void flSizeSource()
{
	if (!fl.src)
		return;
	obs_data_t *s = obs_data_create();
	obs_data_set_int(s, "width", (std::max)(100, flW()));
	obs_data_set_int(s, "height", (std::max)(100, flH() - BAR));
	obs_source_update(fl.src, s);
	obs_data_release(s);
}
static void flMakeSource()
{
	if (fl.src)
		return;
	obs_data_t *s = obs_data_create();
	obs_data_set_string(s, "url", flUrl().c_str());
	obs_data_set_int(s, "width", (std::max)(100, flW()));
	obs_data_set_int(s, "height", (std::max)(100, flH() - BAR));
	obs_data_set_string(s, "css", "body { background-color: rgba(0,0,0,0); margin: 0; }");
	obs_data_set_bool(s, "reroute_audio", true); // som de alerta não toca duas vezes
	obs_data_set_bool(s, "shutdown", false);
	fl.src = obs_source_create_private("browser_source", "MultiChat: chat por cima do jogo", s);
	obs_data_release(s);
	if (fl.src) {
		obs_source_inc_showing(fl.src);
		obs_source_inc_active(fl.src);
	}
}
static void flDropSource()
{
	if (!fl.src)
		return;
	obs_source_dec_active(fl.src);
	obs_source_dec_showing(fl.src);
	obs_source_release(fl.src);
	fl.src = nullptr;
}

// desenha um quadro: copia a imagem do navegador (com transparência) para a janela
static void flFrame()
{
	if (!fl.visible || !fl.hwnd)
		return;
	int w = flW(), h = flH(), cw = w, ch = (std::max)(1, h - BAR);
	if (w != fl.bw || h != fl.bh) {
		if (fl.bmp)
			DeleteObject(fl.bmp);
		BITMAPINFO bi = {};
		bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
		bi.bmiHeader.biWidth = w;
		bi.bmiHeader.biHeight = -h;
		bi.bmiHeader.biPlanes = 1;
		bi.bmiHeader.biBitCount = 32;
		void *p = nullptr;
		fl.bmp = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &p, nullptr, 0);
		fl.bits = (uint8_t *)p;
		fl.bw = w;
		fl.bh = h;
		SelectObject(fl.dc, fl.bmp);
	}
	if (!fl.bits)
		return;
	memset(fl.bits, 0, (size_t)w * h * 4);
	if (fl.src) {
		obs_enter_graphics();
		if (!fl.tr)
			fl.tr = gs_texrender_create(GS_BGRA, GS_ZS_NONE);
		gs_texrender_reset(fl.tr);
		uint32_t sw = obs_source_get_width(fl.src), sh = obs_source_get_height(fl.src);
		if (sw && sh && gs_texrender_begin(fl.tr, cw, ch)) {
			struct vec4 clr;
			vec4_zero(&clr);
			gs_clear(GS_CLEAR_COLOR, &clr, 0.0f, 0);
			gs_ortho(0.0f, (float)sw, 0.0f, (float)sh, -100.0f, 100.0f);
			gs_blend_state_push();
			gs_blend_function_separate(GS_BLEND_SRCALPHA, GS_BLEND_INVSRCALPHA, GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);
			obs_source_video_render(fl.src);
			gs_blend_state_pop();
			gs_texrender_end(fl.tr);
			if (fl.stw != cw || fl.sth != ch) {
				if (fl.st)
					gs_stagesurface_destroy(fl.st);
				fl.st = gs_stagesurface_create(cw, ch, GS_BGRA);
				fl.stw = cw;
				fl.sth = ch;
			}
			gs_stage_texture(fl.st, gs_texrender_get_texture(fl.tr));
			uint8_t *data;
			uint32_t ls;
			if (gs_stagesurface_map(fl.st, &data, &ls)) {
				for (int y = 0; y < ch && y + BAR < h; y++)
					memcpy(fl.bits + (size_t)(y + BAR) * w * 4, data + (size_t)y * ls, (size_t)cw * 4);
				gs_stagesurface_unmap(fl.st);
			}
		}
		obs_leave_graphics();
	}
	if (fl.locked) {
		// travada: cantinhos discretos mostram onde o chat fica (mesmo sem mensagens); os cliques continuam passando
		auto dot = [](int x, int y) {
			if (x < 0 || y < 0 || x >= fl.bw || y >= fl.bh)
				return;
			uint8_t *px = fl.bits + ((size_t)y * fl.bw + x) * 4;
			if (px[3] < 110)
				px[0] = px[1] = px[2] = px[3] = 110; // branco a 43%, já multiplicado
		};
		const int L = 16, top = BAR;
		for (int i = 0; i < L; i++)
			for (int k = 0; k < 2; k++) {
				dot(i, top + k), dot(k, top + i);                   // em cima, à esquerda
				dot(w - 1 - i, top + k), dot(w - 1 - k, top + i);   // em cima, à direita
				dot(i, h - 1 - k), dot(k, h - 1 - i);               // embaixo, à esquerda
				dot(w - 1 - i, h - 1 - k), dot(w - 1 - k, h - 1 - i); // embaixo, à direita
			}
	}
	if (!fl.locked) {
		// destravada: fundo bem leve para ver o tamanho da janela e conseguir pegar nela
		for (int i = BAR * w; i < w * h; i++) {
			uint8_t *px = fl.bits + (size_t)i * 4;
			if (px[3] < 60)
				px[3] = 60;
		}
		// barra roxa com o botão "Travar para jogar"
		RECT bar = {0, 0, w, BAR}, btn = {w - LOCKW, 5, w - 6, BAR - 5};
		HBRUSH b1 = CreateSolidBrush(RGB(139, 108, 255)), b2 = CreateSolidBrush(RGB(255, 255, 255));
		FillRect(fl.dc, &bar, b1);
		FillRect(fl.dc, &btn, b2);
		DeleteObject(b1);
		DeleteObject(b2);
		HFONT f = CreateFontW(-12, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
		HGDIOBJ old = SelectObject(fl.dc, f);
		SetBkMode(fl.dc, TRANSPARENT);
		SetTextColor(fl.dc, RGB(255, 255, 255));
		RECT tx = {10, 0, w - LOCKW - 6, BAR};
		DrawTextW(fl.dc, QString::fromUtf8(T3("Arraste aqui para mover", "Drag here to move", "Arrastra aquí para mover")).toStdWString().c_str(), -1, &tx, DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
		SetTextColor(fl.dc, RGB(42, 26, 102));
		DrawTextW(fl.dc, QString::fromUtf8(T3("Travar para jogar", "Lock while playing", "Bloquear para jugar")).toStdWString().c_str(), -1, &btn, DT_VCENTER | DT_CENTER | DT_SINGLELINE);
		SelectObject(fl.dc, old);
		DeleteObject(f);
		// canto de mudar o tamanho
		for (int y = h - 14; y < h; y++)
			for (int x = w - 14; x < w; x++)
				if (x - (w - 14) + y - (h - 14) >= 14) {
					uint8_t *px = fl.bits + ((size_t)y * w + x) * 4;
					px[0] = 255, px[1] = 108, px[2] = 139, px[3] = 255;
				}
		for (int i = 0; i < BAR * w; i++)
			fl.bits[(size_t)i * 4 + 3] = 255; // GDI apaga a transparência: a barra é toda opaca
	}
	POINT zero = {0, 0};
	SIZE sz = {w, h};
	BLENDFUNCTION bf = {AC_SRC_OVER, 0, (BYTE)(fl.alpha * 255), AC_SRC_ALPHA};
	UpdateLayeredWindow(fl.hwnd, nullptr, nullptr, &sz, fl.dc, &zero, 0, &bf, ULW_ALPHA);
}

static void flMouse(UINT msg, WPARAM wp, LPARAM lp)
{
	if (!fl.src)
		return;
	struct obs_mouse_event e = {};
	POINT p = {(short)LOWORD(lp), (short)HIWORD(lp)};
	if (msg == WM_MOUSEWHEEL)
		ScreenToClient(fl.hwnd, &p);
	e.x = p.x;
	e.y = p.y - BAR;
	if (e.y < 0)
		return;
	if (msg == WM_MOUSEWHEEL)
		obs_source_send_mouse_wheel(fl.src, &e, 0, GET_WHEEL_DELTA_WPARAM(wp));
	else if (msg == WM_MOUSEMOVE)
		obs_source_send_mouse_move(fl.src, &e, false);
	else
		obs_source_send_mouse_click(fl.src, &e, MOUSE_LEFT, msg == WM_LBUTTONUP, 1);
}

static LRESULT CALLBACK flProc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
	switch (msg) {
	case WM_NCHITTEST: {
		if (fl.locked)
			return HTTRANSPARENT;
		POINT p = {(short)LOWORD(lp), (short)HIWORD(lp)};
		ScreenToClient(h, &p);
		int w = flW(), hh = flH();
		bool l = p.x < EDGE, r = p.x >= w - EDGE, t = p.y < 3, b = p.y >= hh - EDGE;
		if (b && r || (p.x >= w - 14 && p.y >= hh - 14))
			return HTBOTTOMRIGHT;
		if (b && l)
			return HTBOTTOMLEFT;
		if (t && l)
			return HTTOPLEFT;
		if (t && r)
			return HTTOPRIGHT;
		if (l)
			return HTLEFT;
		if (r)
			return HTRIGHT;
		if (b)
			return HTBOTTOM;
		if (t)
			return HTTOP;
		if (p.y < BAR)
			return p.x >= w - LOCKW ? HTCLIENT : HTCAPTION;
		return HTCLIENT;
	}
	case WM_LBUTTONUP: {
		int x = (short)LOWORD(lp), y = (short)HIWORD(lp);
		if (y < BAR) {
			if (x >= flW() - LOCKW)
				toggleLock();
			return 0;
		}
		flMouse(msg, wp, lp);
		return 0;
	}
	case WM_LBUTTONDOWN:
	case WM_MOUSEMOVE:
	case WM_MOUSEWHEEL:
		flMouse(msg, wp, lp);
		return 0;
	case WM_GETMINMAXINFO:
		((MINMAXINFO *)lp)->ptMinTrackSize = {240, 160};
		return 0;
	case WM_EXITSIZEMOVE:
		flSizeSource();
		return 0;
	case WM_CLOSE:
		return 0;
	}
	return DefWindowProcW(h, msg, wp, lp);
}

static void flApplyStyle()
{
	LONG ex = GetWindowLongW(fl.hwnd, GWL_EXSTYLE) | WS_EX_LAYERED;
	// travada: o mouse passa direto pela janela, para não atrapalhar o jogo
	ex = fl.locked ? (ex | WS_EX_TRANSPARENT) : (ex & ~WS_EX_TRANSPARENT);
	SetWindowLongW(fl.hwnd, GWL_EXSTYLE, ex);
	if (lockAction)
		lockAction->setChecked(fl.locked);
}

static void flCreate()
{
	if (fl.hwnd)
		return;
	WNDCLASSW wc = {};
	wc.lpfnWndProc = flProc;
	wc.hInstance = GetModuleHandleW(nullptr);
	wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
	wc.lpszClassName = L"MultiChatFlutuante";
	RegisterClassW(&wc);
	config_t *cfg = obs_frontend_get_user_config();
	int x = 100, y = 100, w = 360, h = 560;
	if (cfg && config_has_user_value(cfg, "MultiChat", "FloatW")) {
		x = (int)config_get_int(cfg, "MultiChat", "FloatX");
		y = (int)config_get_int(cfg, "MultiChat", "FloatY");
		w = (std::max)(240, (int)config_get_int(cfg, "MultiChat", "FloatW"));
		h = (std::max)(160, (int)config_get_int(cfg, "MultiChat", "FloatH"));
		if (!QGuiApplication::screenAt(QPoint(x + w / 2, y + h / 2)))
			x = 100, y = 100; // monitor que não existe mais: traz de volta
	}
	fl.hwnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, wc.lpszClassName,
				  L"MultiChat: chat por cima do jogo", WS_POPUP, x, y, w, h, nullptr, nullptr, wc.hInstance, nullptr);
	// some das capturas do OBS e de outros programas (Windows 10 2004 ou mais novo)
	if (!SetWindowDisplayAffinity(fl.hwnd, WDA_EXCLUDEFROMCAPTURE))
		obs_log(LOG_WARNING, "MultiChat: este Windows não deixa esconder a janela das capturas");
	fl.dc = CreateCompatibleDC(nullptr);
	fl.locked = cfg && config_get_bool(cfg, "MultiChat", "FloatLocked");
	fl.alpha = cfg && config_has_user_value(cfg, "MultiChat", "FloatAlpha") ? config_get_double(cfg, "MultiChat", "FloatAlpha") : 0.95;
	flApplyStyle();
	fl.timer = new QTimer();
	QObject::connect(fl.timer, &QTimer::timeout, [] { flFrame(); });
}

static void saveFloat()
{
	config_t *cfg = obs_frontend_get_user_config();
	if (!cfg || !fl.hwnd)
		return;
	RECT r;
	GetWindowRect(fl.hwnd, &r);
	config_set_int(cfg, "MultiChat", "FloatX", r.left);
	config_set_int(cfg, "MultiChat", "FloatY", r.top);
	config_set_int(cfg, "MultiChat", "FloatW", r.right - r.left);
	config_set_int(cfg, "MultiChat", "FloatH", r.bottom - r.top);
	config_set_bool(cfg, "MultiChat", "FloatLocked", fl.locked);
	config_set_bool(cfg, "MultiChat", "FloatOn", fl.visible);
	config_save_safe(cfg, "tmp", nullptr);
}

static void setFloat(bool on)
{
	config_t *cfg = obs_frontend_get_user_config();
	if (on && cfg && !config_get_bool(cfg, "MultiChat", "FloatInfo")) {
		config_set_bool(cfg, "MultiChat", "FloatInfo", true);
		QString menu = QString::fromUtf8(TX_MENU_LOCK);
		QMessageBox::information(
			static_cast<QWidget *>(obs_frontend_get_main_window()), T3("MultiChat: um monitor", "MultiChat: one monitor", "MultiChat: un monitor"),
			QString::fromUtf8(T3(
				"O chat vai aparecer por cima de tudo, para você ler enquanto joga.\n\n"
				"Por que é assim:\n"
				"• A janela NÃO entra no jogo (o overlay do Discord e o da Steam entram). Por isso não tem risco de ban por anti-cheat.\n"
				"• Ela não aparece na live, mesmo se você capturar a tela inteira (precisa do Windows 10 atualizado ou do Windows 11).\n"
				"• Para ela ficar por cima do jogo, deixe o jogo em \"Janela sem bordas\" (Borderless / Fullscreen windowed). "
				"Em \"Tela cheia\" exclusiva nenhuma janela consegue ficar por cima.\n\n"
				"Como usar:\n"
				"1. Arraste pela barra roxa e mude o tamanho pelo canto de baixo.\n"
				"2. Clique em \"Travar para jogar\". Travada, os cliques passam direto para o jogo.\n"
				"3. Para destravar: aba \"Um monitor\" do MultiChat, Ferramentas > \"%1\" "
				"ou um atalho em Configurações > Atalhos (procure \"MultiChat\").",
				"The chat will show on top of everything, so you can read it while you play.\n\n"
				"Why it works this way:\n"
				"• The window does NOT hook into the game (the Discord and Steam overlays do). So there is no anti-cheat ban risk.\n"
				"• It does not show on stream, even if you capture your whole screen (needs an updated Windows 10 or Windows 11).\n"
				"• To stay on top of the game, run the game in \"Borderless window\" (Fullscreen windowed). "
				"In exclusive \"Fullscreen\" no window can stay on top.\n\n"
				"How to use it:\n"
				"1. Drag it by the purple bar and resize it from the bottom corner.\n"
				"2. Click \"Lock while playing\". Locked, clicks go straight to the game.\n"
				"3. To unlock: the \"One monitor\" tab in MultiChat, Tools > \"%1\" "
				"or a hotkey in Settings > Hotkeys (search \"MultiChat\").",
				"El chat va a aparecer encima de todo, para que lo leas mientras juegas.\n\n"
				"Por qué es así:\n"
				"• La ventana NO entra en el juego (el overlay de Discord y el de Steam sí). Por eso no hay riesgo de ban por anti-cheat.\n"
				"• No aparece en el directo, aunque captures toda la pantalla (necesita Windows 10 actualizado o Windows 11).\n"
				"• Para que quede encima del juego, pon el juego en \"Ventana sin bordes\" (Borderless / Fullscreen windowed). "
				"En \"Pantalla completa\" exclusiva ninguna ventana puede quedar encima.\n\n"
				"Cómo usarlo:\n"
				"1. Arrástralo por la barra morada y cambia el tamaño desde la esquina de abajo.\n"
				"2. Haz clic en \"Bloquear para jugar\". Bloqueado, los clics pasan directo al juego.\n"
				"3. Para desbloquear: pestaña \"Un monitor\" de MultiChat, Herramientas > \"%1\" "
				"o un atajo en Ajustes > Atajos (busca \"MultiChat\")."))
				.arg(menu));
	}
	flCreate();
	if (on && !fl.visible) {
		fl.visible = true;
		flMakeSource();
		ShowWindow(fl.hwnd, SW_SHOWNOACTIVATE);
		fl.timer->start(66); // ~15 quadros por segundo: leve e suficiente para ler o chat
		flFrame();
	} else if (!on && fl.visible) {
		fl.visible = false;
		fl.timer->stop();
		ShowWindow(fl.hwnd, SW_HIDE);
		flDropSource(); // fechada não gasta nada
	}
	saveFloat();
	if (floatAction)
		floatAction->setChecked(on);
}

static void lockTip();
static void toggleLock()
{
	if (!fl.visible)
		setFloat(true);
	fl.locked = !fl.locked;
	flApplyStyle();
	flFrame();
	saveFloat();
	if (fl.locked)
		lockTip();
}

// primeira vez que trava: explica como destravar (senão a pessoa fica sem saber)
static void lockTip()
{
	config_t *cfg = obs_frontend_get_user_config();
	if (!cfg || config_get_bool(cfg, "MultiChat", "LockInfo"))
		return;
	config_set_bool(cfg, "MultiChat", "LockInfo", true);
	config_save_safe(cfg, "tmp", nullptr);
	QMessageBox::information(static_cast<QWidget *>(obs_frontend_get_main_window()),
				 T3("MultiChat: chat travado", "MultiChat: chat locked", "MultiChat: chat bloqueado"),
				 QString::fromUtf8(T3(
					 "Pronto! O chat está travado: os cliques passam direto para o jogo, então você não aperta nele sem querer.\n\n"
					 "Para mover ou mudar o tamanho de novo, destrave na aba \"Um monitor\" do MultiChat ou em:\n"
					 "Ferramentas > \"%1\"\n\n"
					 "Dica: em Configurações > Atalhos (procure \"MultiChat\") você escolhe uma tecla para travar e destravar sem sair do jogo.",
					 "Done! The chat is locked: clicks go straight to the game, so you won't click it by accident.\n\n"
					 "To move or resize it again, unlock it in the \"One monitor\" tab in MultiChat or in:\n"
					 "Tools > \"%1\"\n\n"
					 "Tip: in Settings > Hotkeys (search \"MultiChat\") you can pick a key to lock and unlock without leaving the game.",
					 "¡Listo! El chat está bloqueado: los clics pasan directo al juego, así que no lo tocas sin querer.\n\n"
					 "Para moverlo o cambiar el tamaño otra vez, desbloquéalo en la pestaña \"Un monitor\" de MultiChat o en:\n"
					 "Herramientas > \"%1\"\n\n"
					 "Consejo: en Ajustes > Atajos (busca \"MultiChat\") eliges una tecla para bloquear y desbloquear sin salir del juego."))
					 .arg(QString::fromUtf8(TX_MENU_LOCK)));
}

static void floatLock(bool on)
{
	if (on != fl.locked)
		toggleLock();
}
static void floatAlpha(double a)
{
	if (a < 0.3 || a > 1)
		return;
	if (config_t *cfg = obs_frontend_get_user_config()) {
		config_set_double(cfg, "MultiChat", "FloatAlpha", a);
		config_save_safe(cfg, "tmp", nullptr);
	}
	fl.alpha = a;
	flFrame();
}
// a página de configurar manda o link do chat (com os canais); o navegador da janela não enxerga o da doca
static void floatLink(const QString &link)
{
	if (!fromSite(link))
		return;
	config_t *cfg = obs_frontend_get_user_config();
	if (!cfg)
		return;
	const char *old = config_get_string(cfg, "MultiChat", "FloatLink");
	std::string l = link.toStdString();
	if (old && l == old)
		return;
	config_set_string(cfg, "MultiChat", "FloatLink", l.c_str());
	config_save_safe(cfg, "tmp", nullptr);
	if (fl.src) {
		obs_data_t *s = obs_data_create();
		obs_data_set_string(s, "url", flUrl().c_str());
		obs_source_update(fl.src, s);
		obs_data_release(s);
	}
}
static QByteArray floatState()
{
	return QByteArray("{\"on\":") + (fl.visible ? "true" : "false") + ",\"lock\":" + (fl.locked ? "true" : "false") +
	       ",\"alpha\":" + QByteArray::number(fl.alpha, 'f', 2) + "}";
}
static void floatShutdown()
{
	if (!fl.hwnd)
		return;
	bool on = fl.visible;
	saveFloat();
	if (fl.timer)
		fl.timer->stop();
	flDropSource();
	obs_enter_graphics();
	if (fl.st)
		gs_stagesurface_destroy(fl.st);
	if (fl.tr)
		gs_texrender_destroy(fl.tr);
	obs_leave_graphics();
	fl.st = nullptr;
	fl.tr = nullptr;
	DestroyWindow(fl.hwnd);
	fl.hwnd = nullptr;
	if (config_t *cfg = obs_frontend_get_user_config()) {
		config_set_bool(cfg, "MultiChat", "FloatOn", on); // lembra se estava aberta
		config_save_safe(cfg, "tmp", nullptr);
	}
}

// atalhos vêm de outra linha do OBS: manda para a tela fazer
static void hkFloatCb(void *, obs_hotkey_id, obs_hotkey_t *, bool pressed)
{
	if (pressed)
		QMetaObject::invokeMethod(qApp, [] { setFloat(!fl.visible); }, Qt::QueuedConnection);
}
static void hkLockCb(void *, obs_hotkey_id, obs_hotkey_t *, bool pressed)
{
	if (pressed)
		QMetaObject::invokeMethod(qApp, [] { toggleLock(); }, Qt::QueuedConnection);
}
static void onSave(obs_data_t *data, bool saving, void *)
{
	if (saving) {
		obs_data_array_t *a = obs_hotkey_save(hkFloat), *b = obs_hotkey_save(hkLock);
		obs_data_set_array(data, "multichat-hk-float", a);
		obs_data_set_array(data, "multichat-hk-lock", b);
		obs_data_array_release(a);
		obs_data_array_release(b);
	} else {
		obs_data_array_t *a = obs_data_get_array(data, "multichat-hk-float"), *b = obs_data_get_array(data, "multichat-hk-lock");
		obs_hotkey_load(hkFloat, a);
		obs_hotkey_load(hkLock, b);
		obs_data_array_release(a);
		obs_data_array_release(b);
	}
}

// a doca é criada logo que o OBS carrega o plugin, ainda vazia: assim o OBS
// devolve ela para o lugar onde a pessoa deixou. O navegador entra depois.
static QWidget *makeBox()
{
	auto *box = new QWidget();
	auto *lay = new QVBoxLayout(box);
	lay->setContentsMargins(0, 0, 0, 0);
	box->setMinimumSize(220, 160);
	return box;
}

static QCefWidget *fillBrowser(QWidget *box, const std::string &url)
{
	QCefWidget *web = cef->create_widget(box, url, nullptr);
	web->allowAllPopups(true); // links do chat abrem numa janela
	box->layout()->addWidget(web);
	return web;
}

static void bringFront(QDockWidget *d)
{
	d->setVisible(true);
	d->show();
	d->raise();
	if (d->isFloating()) {
		if (!QGuiApplication::screenAt(d->geometry().center()) && d->parentWidget()) {
			QWidget *w = d->parentWidget()->window();
			d->move(w->geometry().center() - QPoint(d->width() / 2, d->height() / 2));
		}
		d->activateWindow();
	}
}

static QDockWidget *findDock(const char *id)
{
	auto *main = static_cast<QMainWindow *>(obs_frontend_get_main_window());
	return main ? main->findChild<QDockWidget *>(id) : nullptr;
}

static void loadBrowsers()
{
	cef = obs_browser_init_panel();
	if (!cef) {
		obs_log(LOG_ERROR, "obs-browser não encontrado: o MultiChat não abriu nas docas");
		return;
	}
	cef->init_browser();
	cef->wait_for_browser_init();

	// para testes: [MultiChat] Site=http://localhost:8080/ na configuração do OBS troca o endereço
	config_t *cfg = obs_frontend_get_user_config();
	const char *alt = cfg ? config_get_string(cfg, "MultiChat", "Site") : nullptr;
	std::string site = alt && *alt ? alt : SITE;
	siteUrl = site;
	QCefWidget *chatWeb = fillBrowser(boxChat, site + "plugin.html");
	QCefWidget *configWeb = fillBrowser(boxConfig, site + "?plugin=1");
	// a página de configurar fica sabendo como falar com o plugin
	if (server && server->isListening()) {
		// [MultiChat] Teste=true: modo de teste (quem desenvolve pode usar o canal de outra pessoa)
		bool teste = cfg && config_get_bool(cfg, "MultiChat", "Teste");
		std::string js = "window.MC_PLUGIN={port:" + std::to_string(server->serverPort()) + ",t:\"" + token.toStdString() + "\",v:\"" + PLUGIN_VERSION + "\",up:1" + (teste ? ",teste:true" : "") + "};window.dispatchEvent(new Event(\"mc-plugin\"));";
		js = onlySite(js);
		configWeb->setStartupScript(js);
		configWeb->setURL(site + "?plugin=1");
		chatWeb->setStartupScript(js); // a doca do chat também abre links no navegador padrão
		chatWeb->setURL(site + "plugin.html");
	}

	// doca fechada e aberta de novo: o navegador do OBS volta branco ou preto (não redesenha).
	// Igual às docas de navegador do próprio OBS: fecha o navegador quando a doca fecha e cria outro ao abrir
	// (trocar de aba entre docas não conta)
	std::string js = server && server->isListening()
				 ? "window.MC_PLUGIN={port:" + std::to_string(server->serverPort()) + ",t:\"" + token.toStdString() + "\",v:\"" + PLUGIN_VERSION + "\",up:1" +
					   (cfg && config_get_bool(cfg, "MultiChat", "Teste") ? ",teste:true" : "") +
					   "};window.dispatchEvent(new Event(\"mc-plugin\"));"
				 : "";
	js = onlySite(js);
	pluginJs = js;
	if (cfg && config_get_bool(cfg, "MultiChat", "FloatOn"))
		setFloat(true); // estava aberta quando o OBS fechou
	auto reviver = [js](const char *id, QWidget *box, QCefWidget *first, const std::string &url) {
		QDockWidget *d = findDock(id);
		if (!d)
			return;
		auto web = std::make_shared<QCefWidget *>(first);
		auto gen = std::make_shared<int>(0);
		// igual às docas de navegador do próprio OBS: fechou, desliga o navegador (não fica preto);
		// ao reabrir, o próprio componente cria um navegador novo com o mesmo endereço
		QObject::connect(d, &QDockWidget::visibilityChanged, d, [d, web, gen](bool visible) {
			++*gen;
			if (visible || !*web)
				return;
			int g = *gen;
			QTimer::singleShot(1500, d, [d, web, gen, g] {
				// espera: ao arrastar/encaixar a doca o Qt esconde ela por um instante
				if (*gen != g || d->toggleViewAction()->isChecked())
					return;
				obs_log(LOG_INFO, "MultiChat: doca fechada, navegador desligado");
				(*web)->closeBrowser();
			});
		});
	};
	// reabrir pelo menu Painéis: traz a doca para a frente (aba escondida atrás de outra, ou solta fora da tela)
	auto toFront = [](const char *id) {
		QDockWidget *d = findDock(id);
		if (!d)
			return;
		QObject::connect(d->toggleViewAction(), &QAction::toggled, d, [d](bool on) {
			if (on)
				QTimer::singleShot(0, d, [d] { bringFront(d); });
		});
	};
	toFront(DOCK_CHAT);
	toFront(DOCK_CONFIG);
	reviver(DOCK_CHAT, boxChat, chatWeb, site + "plugin.html");
	reviver(DOCK_CONFIG, boxConfig, configWeb, site + "?plugin=1");

	// primeira vez: mostra as duas docas; depois o OBS lembra onde a pessoa deixou
	if (cfg && !config_get_bool(cfg, "MultiChat", "Shown")) {
		if (QDockWidget *d = findDock(DOCK_CHAT))
			d->setVisible(true);
		if (QDockWidget *d = findDock(DOCK_CONFIG)) {
			d->setFloating(true);
			d->resize(520, 760);
			d->setVisible(true);
		}
		config_set_bool(cfg, "MultiChat", "Shown", true);
		config_save_safe(cfg, "tmp", nullptr);
	}
}

static void onEvent(enum obs_frontend_event event, void *)
{
	if (event == OBS_FRONTEND_EVENT_FINISHED_LOADING)
		loadBrowsers();
	if (event == OBS_FRONTEND_EVENT_EXIT)
		floatShutdown(); // fecha antes do OBS desligar o navegador
}

bool obs_module_load(void)
{
	boxChat = makeBox();
	boxConfig = makeBox();
	obs_frontend_add_dock_by_id(DOCK_CHAT, "MultiChat", boxChat);
	obs_frontend_add_dock_by_id(DOCK_CONFIG, "MultiChat: configurar", boxConfig);

	// Ferramentas → MultiChat: chat (abre a doca do chat de novo se a pessoa fechou)
	auto *chatAction = static_cast<QAction *>(obs_frontend_add_tools_menu_qaction("MultiChat: chat"));
	QObject::connect(chatAction, &QAction::triggered, [] {
		if (QDockWidget *d = findDock(DOCK_CHAT))
			bringFront(d); // sempre mostra, mesmo se a marca do menu Painéis estiver trocada
	});
	// Ferramentas → MultiChat: configurar
	auto *action = static_cast<QAction *>(obs_frontend_add_tools_menu_qaction("MultiChat: configurar"));
	QObject::connect(action, &QAction::triggered, [] {
		if (QDockWidget *d = findDock(DOCK_CONFIG))
			bringFront(d);
	});

	// Ferramentas → MultiChat: chat por cima do jogo (para quem tem um monitor só)
	floatAction = static_cast<QAction *>(obs_frontend_add_tools_menu_qaction(TX_MENU_FLOAT));
	floatAction->setCheckable(true);
	QObject::connect(floatAction, &QAction::triggered, [](bool on) { setFloat(on); });
	lockAction = static_cast<QAction *>(obs_frontend_add_tools_menu_qaction(TX_MENU_LOCK));
	lockAction->setCheckable(true);
	QObject::connect(lockAction, &QAction::triggered, [] { toggleLock(); });
	hkFloat = obs_hotkey_register_frontend("multichat.flutuante", T3("MultiChat: mostrar/esconder o chat por cima do jogo", "MultiChat: show/hide the chat over the game", "MultiChat: mostrar/ocultar el chat sobre el juego"), hkFloatCb, nullptr);
	hkLock = obs_hotkey_register_frontend("multichat.travar", T3("MultiChat: travar/destravar o chat por cima do jogo", "MultiChat: lock/unlock the chat over the game", "MultiChat: bloquear/desbloquear el chat sobre el juego"), hkLockCb, nullptr);
	obs_frontend_add_save_callback(onSave, nullptr);

	startServer();
	obs_frontend_add_event_callback(onEvent, nullptr);
	obs_log(LOG_INFO, "MultiChat carregado (versão %s)", PLUGIN_VERSION);
	return true;
}

void obs_module_unload(void)
{
	obs_frontend_remove_event_callback(onEvent, nullptr);
	obs_frontend_remove_save_callback(onSave, nullptr);
	obs_hotkey_unregister(hkFloat);
	obs_hotkey_unregister(hkLock);
	if (updThread.joinable())
		updThread.join(); // fechou no meio do download: espera terminar antes de sair
	if (updCode == 2) {
		// o instalador espera o OBS terminar de fechar e troca o plugin sem mostrar janelas
		std::wstring file = updFile.toStdWString();
		ShellExecuteW(nullptr, L"open", file.c_str(), L"/VERYSILENT /SUPPRESSMSGBOXES /NORESTART", nullptr,
			      SW_HIDE);
	}
}

const char *obs_module_description(void)
{
	return "MultiChat: chat da Twitch, Kick, TikTok e YouTube juntos no OBS";
}
