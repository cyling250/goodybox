#pragma once

#include <QDialog>
#include <QLineEdit>

class QLabel;
class QPushButton;

namespace goodybox {

class AppServices; // 前置声明须在命名空间内（/permissive- 下全局前向声明
                   // 会让定义处参数解析到 goodybox::AppServices 而签名失配）

// ============================================================
// 同步账号三弹窗（T-132，用户批注「登录和注册应该是两个弹窗才对」）：
//   SyncLoginDialog    登录（用户名/密码/服务器地址预填可改）
//   SyncRegisterDialog 注册（多邀请码；服务端关闭注册时 403 就地显示）
//   SyncPasswordDialog 改密（旧密码/新密码/确认；仅登录态可用）
// 共性：模态、回车提交、错误就地显示（服务端 {"error"} 契约文案直出，
// [HTTP <status>] 前缀是调用方 401 判据，不进用户视线）；
// 成功后 accept() 由调用方刷新账号卡与状态行。密码不落盘。
//
// 登录↔注册互切（学 yudao 登录页 LOGIN/REGISTER 状态机，frontend/03 §3.5.1）：
// 弹窗底部「去注册/去登录」链位关当前窗并置切换标志，runSyncAccountFlow
// 按标志开下一张（仍各自独立弹窗），已填用户名与服务器地址随行——
// 登录 401「用户名或密码错误」的新用户 / 403「邀请码错误」就地可转注册，
// 不必关窗重找入口。
// ============================================================

// 账号弹窗流（登录/注册互切循环）：返回 true = 已登录成功（登录或注册任一
// 成功，token 已落 ini）；false = 用户取消。startRegister = 先弹注册
//（设置页「注册…」入口）。401 失效重登链路（MainWindow）同走本入口。
bool runSyncAccountFlow(AppServices *services, QWidget *parent,
                        bool startRegister = false);

class SyncLoginDialog : public QDialog
{
    Q_OBJECT
public:
    explicit SyncLoginDialog(AppServices *services, QWidget *parent = nullptr);

    // 互切带回：预填用户名（来自注册窗）/已填用户名（带去注册窗）/
    // 是否点了「去注册」（点开关随 reject）
    void setUsername(const QString &user) { m_userEdit->setText(user); }
    QString username() const { return m_userEdit->text().trimmed(); }
    bool switchRequested() const { return m_switchRequested; }

protected:
    void showEvent(QShowEvent *event) override; // 开窗淡入（motion::windowIn）

private:
    void submit();

    AppServices *m_services;
    QLineEdit *m_serverEdit = nullptr;
    QLineEdit *m_userEdit = nullptr;
    QLineEdit *m_passEdit = nullptr;
    QLabel *m_error = nullptr;
    QPushButton *m_submit = nullptr;
    bool m_switchRequested = false;
};

class SyncRegisterDialog : public QDialog
{
    Q_OBJECT
public:
    explicit SyncRegisterDialog(AppServices *services, QWidget *parent = nullptr);

    // 互切带回：预填用户名（来自登录窗）/是否点了「去登录」
    void setUsername(const QString &user) { m_userEdit->setText(user); }
    QString username() const { return m_userEdit->text().trimmed(); }
    bool switchRequested() const { return m_switchRequested; }

protected:
    void showEvent(QShowEvent *event) override; // 开窗淡入（motion::windowIn）

private:
    void submit();

    AppServices *m_services;
    QLineEdit *m_serverEdit = nullptr;
    QLineEdit *m_userEdit = nullptr;
    QLineEdit *m_passEdit = nullptr;
    QLineEdit *m_inviteEdit = nullptr;
    QLabel *m_error = nullptr;
    QPushButton *m_submit = nullptr;
    bool m_switchRequested = false;
};

class SyncPasswordDialog : public QDialog
{
    Q_OBJECT
public:
    explicit SyncPasswordDialog(AppServices *services, QWidget *parent = nullptr);

protected:
    void showEvent(QShowEvent *event) override; // 开窗淡入（motion::windowIn）

private:
    void submit();

    AppServices *m_services;
    QLineEdit *m_oldEdit = nullptr;
    QLineEdit *m_newEdit = nullptr;
    QLineEdit *m_confirmEdit = nullptr;
    QLabel *m_error = nullptr;
    QPushButton *m_submit = nullptr;
};

} // namespace goodybox
