#ifndef PLUGINCONTROLPAGE_H
#define PLUGINCONTROLPAGE_H

#include "pluginadminmodel.h"

#include <QWidget>
class QLabel;
class PluginManager;
class QPushButton;
class QTableWidget;
class QPlainTextEdit;

class PluginControlPage : public QWidget
{
    Q_OBJECT

public:
    explicit PluginControlPage(QWidget* parent = nullptr);

    void setPluginManager(PluginManager* manager);
    void setAdministrator(bool administrator);

signals:
    void backRequested();
    void openPluginRequested(const QString& pluginId);

public slots:
    void refresh();

private slots:
    void loadPluginFromFile();
    void startSelectedPlugin();
    void stopSelectedPlugin();
    void reloadSelectedPlugin();
    void openSelectedPlugin();
    void enableSelectedPlugin();
    void disableSelectedPlugin();
    void unloadSelectedPlugin();

private:
    QString selectedPluginId() const;
    void runPluginAction(const PluginAdminModel::ActionResult& result);
    void updateSelection();

private:
    PluginManager* m_manager;
    PluginAdminModel m_model;
    QLabel* m_summaryLabel;
    QTableWidget* m_table;
    QPlainTextEdit* m_details;
    QPushButton* m_loadButton;
    QPushButton* m_refreshButton;
    QPushButton* m_startButton;
    QPushButton* m_stopButton;
    QPushButton* m_reloadButton;
    QPushButton* m_openButton;
    QPushButton* m_enableButton;
    QPushButton* m_disableButton;
    QPushButton* m_unloadButton;
    QPushButton* m_backButton;
};

#endif // PLUGINCONTROLPAGE_H
