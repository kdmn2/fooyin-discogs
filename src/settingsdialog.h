#pragma once

#include "settings.h"

#include <QDialog>

class QCheckBox;
class QLineEdit;
class QTableWidget;

namespace Fooyin {
class SettingsManager;
}

namespace Discogs {
class Client;

class SettingsDialog : public QDialog
{
    Q_OBJECT

public:
    //! @p saveToken stores the token securely
    SettingsDialog(Fooyin::SettingsManager* settings, Client* client,
                   std::function<void(const QString&)> saveToken, QWidget* parent = nullptr);

    void accept() override;

private:
    [[nodiscard]] QWidget* createGeneralTab();
    [[nodiscard]] QWidget* createArtworkTab();
    [[nodiscard]] QWidget* createMappingsTab();
    void fillMappings(const Mappings& mappings);
    [[nodiscard]] Mappings readMappings() const;
    void moveMapping(int offset);
    [[nodiscard]] QCheckBox* option(const QString& text, bool Config::*member, QWidget* parent);

    Fooyin::SettingsManager* m_settings;
    Client* m_client;
    std::function<void(const QString&)> m_saveToken;
    Config m_config;

    QLineEdit* m_token;
    QLineEdit* m_albumName;
    QLineEdit* m_artistName;
    QTableWidget* m_table;
    QList<std::pair<QCheckBox*, bool Config::*>> m_options;
};
} // namespace Discogs
