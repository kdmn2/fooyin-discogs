#include "discogsplugin.h"

#include "client.h"
#include "settingsdialog.h"
#include "taggerdialog.h"
#include "trackadapter.h"

#include <core/accountstore.h>
#include <core/engine/audioloader.h>
#include <core/library/musiclibrary.h>
#include <core/network/networkaccessmanager.h>
#include <core/plugins/coreplugincontext.h>
#include <gui/guiconstants.h>
#include <gui/plugins/guiplugincontext.h>
#include <gui/trackselectioncontroller.h>
#include <utils/actions/actionmanager.h>
#include <utils/actions/command.h>
#include <utils/settings/settingsmanager.h>
#include <utils/utils.h>

#include <QAction>
#include <QApplication>
#include <QDesktopServices>
#include <QDialog>
#include <QFutureWatcher>
#include <QMainWindow>
#include <QMenu>
#include <QMessageBox>
#include <QUrl>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace Discogs {
namespace {
const auto AccountName = u"Plugin/Discogs"_s;
const auto TokenField  = u"Token"_s;

class SettingsProvider : public Fooyin::PluginSettingsProvider
{
public:
    explicit SettingsProvider(std::function<QDialog*(QWidget*)> create)
        : m_create{std::move(create)}
    { }

protected:
    QDialog* createSettings(QWidget* parent) override
    {
        return m_create(parent);
    }

private:
    std::function<QDialog*(QWidget*)> m_create;
};
} // namespace

DiscogsPlugin::DiscogsPlugin()  = default;
DiscogsPlugin::~DiscogsPlugin() = default;

void DiscogsPlugin::initialise(const Fooyin::CorePluginContext& context)
{
    m_library     = context.library;
    m_settings    = context.settingsManager;
    m_audioLoader = context.audioLoader;
    m_client      = new Client(context.networkAccess, this);
    m_accounts    = std::make_unique<Fooyin::AccountStore>(context.dbPool);

    // The keyring may be slow to answer, so don't block startup on it
    using Values  = std::optional<Fooyin::AccountStore::Values>;
    auto* watcher = new QFutureWatcher<Values>(this);
    QObject::connect(watcher, &QFutureWatcher<Values>::finished, this, [this, watcher] {
        watcher->deleteLater();
        if(watcher->future().resultCount() > 0) {
            if(const Values values = watcher->result(); values && !m_client->hasToken()) {
                if(const auto it = values->find(TokenField); it != values->cend()) {
                    m_client->setToken(it->second);
                }
            }
        }
    });
    watcher->setFuture(m_accounts->loadAsync(AccountName, {TokenField}));
}

void DiscogsPlugin::initialise(const Fooyin::GuiPluginContext& context)
{
    m_actionManager  = context.actionManager;
    m_trackSelection = context.trackSelection;

    const auto addAction = [this](const QString& id, const QString& text, auto slot, auto enabled) {
        auto* action = new QAction(text, this);
        QObject::connect(action, &QAction::triggered, this, slot);
        auto* command = m_actionManager->registerAction(action, Fooyin::Id{u"Tagging.Discogs."_s + id});
        command->setDescription(tr("Discogs: %1").arg(text));
        command->setCategories({tr("Tagging"), tr("Discogs")});
        m_trackSelection->setSelectionActionValidator(
            command->action(), [enabled](const Fooyin::TrackSelection& sel) { return enabled(sel.tracks); });
        m_actions.append(command->action());
    };

    const auto writable = [this](const Fooyin::TrackList& tracks) { return canWrite(tracks); };
    const auto hasTag   = [](const QString& tag) {
        return [tag](const Fooyin::TrackList& tracks) {
            return !tracks.empty() && !readTag(tracks.front(), tag).isEmpty();
        };
    };

    addAction(u"Write"_s, tr("Write tags from Discogs…"), [this] { openTagger(false); }, writable);
    addAction(u"Update"_s, tr("Update tags from stored release"), [this] { openTagger(true); },
              [this](const Fooyin::TrackList& tracks) { return canWrite(tracks) && commonReleaseId(tracks) > 0; });
    addAction(
        u"ReleasePage"_s, tr("Open release page"),
        [this] { openWebPage(u"release"_s, u"DISCOGS_RELEASE_ID"_s); }, hasTag(u"DISCOGS_RELEASE_ID"_s));
    addAction(
        u"MasterPage"_s, tr("Open master release page"),
        [this] { openWebPage(u"master"_s, u"DISCOGS_MASTER_RELEASE_ID"_s); },
        hasTag(u"DISCOGS_MASTER_RELEASE_ID"_s));
    addAction(
        u"ArtistPage"_s, tr("Open artist page"), [this] { openWebPage(u"artist"_s, u"DISCOGS_ARTIST_ID"_s); },
        hasTag(u"DISCOGS_ARTIST_ID"_s));

    namespace Menus = Fooyin::Constants::Menus::Context;
    m_trackSelection->registerTrackContextSubmenu(this, Fooyin::TrackContextMenuArea::Track, Menus::TrackSelection,
                                                  Menus::Tagging, tr("Tagging"), Menus::TrackFinalSeparator);
    m_trackSelection->registerTrackContextDynamicSubmenu(
        this, Fooyin::TrackContextMenuArea::Track, Menus::Tagging, "Fooyin.Menu.Tagging.Discogs", tr("Discogs"),
        [this](QMenu* menu, const Fooyin::TrackSelection& sel) {
            for(QAction* action : std::as_const(m_actions)) {
                action->setEnabled(m_trackSelection->selectionActionEnabled(action, sel).value_or(true));
                menu->addAction(action);
            }
            menu->addSeparator();
            auto* settings = menu->addAction(tr("Settings…"));
            QObject::connect(settings, &QAction::triggered, this, [this] {
                auto* dialog = createSettingsDialog(Fooyin::Utils::getMainWindow());
                dialog->setAttribute(Qt::WA_DeleteOnClose);
                dialog->show();
            });
        });
}

std::unique_ptr<Fooyin::PluginSettingsProvider> DiscogsPlugin::settingsProvider() const
{
    return std::make_unique<SettingsProvider>([this](QWidget* parent) { return createSettingsDialog(parent); });
}

QDialog* DiscogsPlugin::createSettingsDialog(QWidget* parent) const
{
    return new SettingsDialog(
        m_settings, m_client,
        [accounts = m_accounts.get()](const QString& token) {
            if(!accounts->save(AccountName, {{TokenField, token}})) {
                QMessageBox::warning(Fooyin::Utils::getMainWindow(), tr("Discogs Tagger"),
                                     tr("The access token could not be stored. It will be used until fooyin "
                                        "is closed."));
            }
        },
        parent);
}

Fooyin::TrackList DiscogsPlugin::selection() const
{
    const auto* sel = m_trackSelection->selectedSelection();
    return sel ? sel->tracks : Fooyin::TrackList{};
}

bool DiscogsPlugin::canWrite(const Fooyin::TrackList& tracks) const
{
    return !tracks.empty() && std::ranges::all_of(tracks, [this](const Fooyin::Track& track) {
        return track.isMetadataEditable(m_audioLoader->canWriteMetadata(track));
    });
}

void DiscogsPlugin::openTagger(bool useStoredId)
{
    const Fooyin::TrackList tracks = selection();
    if(!canWrite(tracks)) {
        return;
    }

    QPointer<QWidget> window = Fooyin::Utils::getMainWindow();
    auto* dialog             = new TaggerDialog(
        m_client, m_library, m_settings, tracks,
        [this] {
            // Blocks, so the tagger can pick up the new settings afterwards
            const std::unique_ptr<QDialog> settings{createSettingsDialog(QApplication::activeModalWidget())};
            settings->exec();
        },
        window);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    // Modal so the selection can't be retagged elsewhere while it is being matched
    dialog->setModal(true);
    dialog->show();

    if(useStoredId) {
        dialog->loadRelease(commonReleaseId(tracks));
    }
}

void DiscogsPlugin::openWebPage(const QString& kind, const QString& tag) const
{
    const Fooyin::TrackList tracks = selection();
    if(tracks.empty()) {
        return;
    }
    if(const qint64 id = readTag(tracks.front(), tag).value(0).toLongLong(); id > 0) {
        QDesktopServices::openUrl(QUrl{u"https://www.discogs.com/%1/%2"_s.arg(kind).arg(id)});
    }
}
} // namespace Discogs
