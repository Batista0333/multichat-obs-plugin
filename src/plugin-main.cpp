// MultiChat para OBS: cria as docas do MultiChat sozinho.
// As docas carregam o site, então toda melhoria publicada chega sem baixar de novo.
// Nada sai do PC: logins e escolhas ficam guardados no navegador do próprio OBS.
#include <obs-module.h>
#include <obs-frontend-api.h>
#include <util/platform.h>
#include <util/util.hpp>
#include <QAction>
#include <QDockWidget>
#include <QMainWindow>
#include <QVBoxLayout>
#include <QWidget>
#include "browser-panel.hpp"
#include "plugin-support.h"

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE(PLUGIN_NAME, "pt-BR")

static const char *SITE = "https://multichat-ponte.onrender.com/";
static const char *DOCK_CHAT = "multichat-chat";
static const char *DOCK_CONFIG = "multichat-config";

static QCef *cef = nullptr;

// a doca: uma caixa com o navegador do OBS dentro
static QWidget *makeBrowser(const std::string &url)
{
	auto *box = new QWidget();
	auto *lay = new QVBoxLayout(box);
	lay->setContentsMargins(0, 0, 0, 0);
	QCefWidget *web = cef->create_widget(box, url, nullptr);
	web->allowAllPopups(true); // links do chat abrem numa janela
	lay->addWidget(web);
	box->setMinimumSize(220, 160);
	return box;
}

static QDockWidget *findDock(const char *id)
{
	auto *main = static_cast<QMainWindow *>(obs_frontend_get_main_window());
	return main ? main->findChild<QDockWidget *>(id) : nullptr;
}

static void createDocks()
{
	cef = obs_browser_init_panel();
	if (!cef) {
		obs_log(LOG_ERROR, "obs-browser não encontrado: as docas do MultiChat não foram criadas");
		return;
	}
	cef->init_browser();
	cef->wait_for_browser_init();

	// para testes: [MultiChat] Site=http://localhost:8080/ na configuração do OBS troca o endereço
	config_t *cfg = obs_frontend_get_user_config();
	const char *alt = cfg ? config_get_string(cfg, "MultiChat", "Site") : nullptr;
	std::string site = alt && *alt ? alt : SITE;
	obs_frontend_add_dock_by_id(DOCK_CHAT, "MultiChat", makeBrowser(site + "plugin.html"));
	obs_frontend_add_dock_by_id(DOCK_CONFIG, "MultiChat: configurar", makeBrowser(site + "?plugin=1"));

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

	// Ferramentas → MultiChat: configurar
	auto *action = static_cast<QAction *>(obs_frontend_add_tools_menu_qaction("MultiChat: configurar"));
	QObject::connect(action, &QAction::triggered, [] {
		if (QDockWidget *d = findDock(DOCK_CONFIG)) {
			d->setVisible(true);
			d->raise();
		}
	});
}

static void onEvent(enum obs_frontend_event event, void *)
{
	if (event == OBS_FRONTEND_EVENT_FINISHED_LOADING)
		createDocks();
}

bool obs_module_load(void)
{
	obs_frontend_add_event_callback(onEvent, nullptr);
	obs_log(LOG_INFO, "MultiChat carregado (versão %s)", PLUGIN_VERSION);
	return true;
}

void obs_module_unload(void)
{
	obs_frontend_remove_event_callback(onEvent, nullptr);
}

const char *obs_module_description(void)
{
	return "MultiChat: chat da Twitch, Kick, TikTok e YouTube juntos no OBS";
}
