// ui/FirstRunWizard.h — first-launch wizard: language, theme, data location,
// offline account creation, first version pick.
#pragma once

#include <QWizard>

namespace OpenBlock {

class FirstRunWizard : public QWizard {
    Q_OBJECT
   public:
    explicit FirstRunWizard(QWidget* parent = nullptr);
    void accept() override;

   private:
    QString m_language = QStringLiteral("en");
    QString m_theme = QStringLiteral("system");
    QString m_username;
    QString m_versionId;
    bool m_createOfflineAccount = false;
};

}  // namespace OpenBlock
