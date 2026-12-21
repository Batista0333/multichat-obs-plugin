// MultiChat para OBS: cria as docas do MultiChat sozinho.
// As docas carregam o site, então toda melhoria publicada chega sem baixar de novo.
// Nada sai do PC: logins e escolhas ficam guardados no navegador do próprio OBS.
#include <obs-module.h>
#include <obs-frontend-api.h>
#include <util/platform.h>
#include <util/util.hpp>
#include <QAction>
#include <QRandomGenerator>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>
#include <QUrlQuery>
#include <QDesktopServices>
#include <QDockWidget>
#include <QMainWindow>
#include <QVBoxLayout>
#include <QWidget>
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
					if (link.startsWith("https://github.com/Batista0333/multichat-obs-plugin/"))
						startUpdate(link);
					return reply(sock, 200, QByteArray("{\"result\":\"") + updNames[updCode.load()] + "\"}");
				}
				if (url.path() == "/place" && (kind == "overlay" || kind == "contador") &&
				    link.startsWith("http")) {
					QString r = placeSource(kind, link, q);
					return reply(sock, 200, "{\"result\":\"" + r.toUtf8() + "\"}");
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
	QCefWidget *chatWeb = fillBrowser(boxChat, site + "plugin.html");
	QCefWidget *configWeb = fillBrowser(boxConfig, site + "?plugin=1");
	// a página de configurar fica sabendo como falar com o plugin
	if (server && server->isListening()) {
		// [MultiChat] Teste=true: modo de teste (quem desenvolve pode usar o canal de outra pessoa)
		bool teste = cfg && config_get_bool(cfg, "MultiChat", "Teste");
		std::string js = "window.MC_PLUGIN={port:" + std::to_string(server->serverPort()) + ",t:\"" + token.toStdString() + "\",v:\"" + PLUGIN_VERSION + "\",up:1" + (teste ? ",teste:true" : "") + "};window.dispatchEvent(new Event(\"mc-plugin\"));";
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

	startServer();
	obs_frontend_add_event_callback(onEvent, nullptr);
	obs_log(LOG_INFO, "MultiChat carregado (versão %s)", PLUGIN_VERSION);
	return true;
}

void obs_module_unload(void)
{
	obs_frontend_remove_event_callback(onEvent, nullptr);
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
