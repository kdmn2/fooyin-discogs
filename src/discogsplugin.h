#pragma once

#include <core/plugins/coreplugin.h>
#include <core/plugins/plugin.h>
#include <core/track.h>
#include <gui/plugins/guiplugin.h>
#include <gui/plugins/pluginconfigguiplugin.h>

#include <QObject>
#include <QPointer>

#include <memory>

class QAction;
class QDialog;
class QWidget;

namespace Fooyin {
class AccountStore;
class ActionManager;
class AudioLoader;
class MusicLibrary;
class SettingsManager;
class TrackSelectionController;
} // namespace Fooyin

namespace Discogs {
class Client;

class DiscogsPlugin : public QObject,
                      public Fooyin::Plugin,
                      public Fooyin::CorePlugin,
                      public Fooyin::GuiPlugin,
                      public Fooyin::PluginConfigGuiPlugin
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID FOOYIN_PLUGIN_IID FILE "discogs.json")
    Q_INTERFACES(Fooyin::Plugin Fooyin::CorePlugin Fooyin::GuiPlugin Fooyin::PluginConfigGuiPlugin)

public:
    DiscogsPlugin();
    ~DiscogsPlugin() override;

    void initialise(const Fooyin::CorePluginContext& context) override;
    void initialise(const Fooyin::GuiPluginContext& context) override;
    [[nodiscard]] std::unique_ptr<Fooyin::PluginSettingsProvider> settingsProvider() const override;

private:
    [[nodiscard]] QDialog* createSettingsDialog(QWidget* parent) const;
    void openTagger(bool useStoredId);
    void openWebPage(const QString& kind, const QString& tag) const;
    [[nodiscard]] Fooyin::TrackList selection() const;
    [[nodiscard]] bool canWrite(const Fooyin::TrackList& tracks) const;

    Fooyin::MusicLibrary* m_library{nullptr};
    Fooyin::SettingsManager* m_settings{nullptr};
    std::shared_ptr<Fooyin::AudioLoader> m_audioLoader;
    Fooyin::ActionManager* m_actionManager{nullptr};
    Fooyin::TrackSelectionController* m_trackSelection{nullptr};
    std::unique_ptr<Fooyin::AccountStore> m_accounts;
    Client* m_client{nullptr};
    QList<QAction*> m_actions;
};
} // namespace Discogs
