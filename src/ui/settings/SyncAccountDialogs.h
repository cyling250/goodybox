#pragma once

#include <QDialog>

class QLabel;
class QLineEdit;
class QPushButton;

namespace goodybox {

class AppServices; // 前置声明须在命名空间内（/permissive- 下全局前向声明
                   // 会让定义处参数解析到 goodybox::AppServices 而签名失配）

// ============================================================
// 同步账号三弹窗（T-132，用户批注「登录和注册应该是两个弹窗才对」）：
//   SyncLoginDialog    登录（用户名/密码/服务器地址预填可改）
//   SyncRegisterDialog 注册（多邀请码；服务端关闭注册时 403 就地显示）
//   SyncPasswordDialog 改密（旧密码/新密码/确认；仅登录态可用）
// 共性：模态、回车提交、错误就地显示（服务端 {"error"} 文案直出）；
// 成功后 accept() 由调用方刷新账号卡与状态行。密码不落盘。
// ============================================================

class SyncLoginDialog : public QDialog
{
    Q_OBJECT
public:
    explicit SyncLoginDialog(AppServices *services, QWidget *parent = nullptr);

private:
    void submit();

    AppServices *m_services;
    QLineEdit *m_serverEdit = nullptr;
    QLineEdit *m_userEdit = nullptr;
    QLineEdit *m_passEdit = nullptr;
    QLabel *m_error = nullptr;
    QPushButton *m_submit = nullptr;
};

class SyncRegisterDialog : public QDialog
{
    Q_OBJECT
public:
    explicit SyncRegisterDialog(AppServices *services, QWidget *parent = nullptr);

private:
    void submit();

    AppServices *m_services;
    QLineEdit *m_serverEdit = nullptr;
    QLineEdit *m_userEdit = nullptr;
    QLineEdit *m_passEdit = nullptr;
    QLineEdit *m_inviteEdit = nullptr;
    QLabel *m_error = nullptr;
    QPushButton *m_submit = nullptr;
};

class SyncPasswordDialog : public QDialog
{
    Q_OBJECT
public:
    explicit SyncPasswordDialog(AppServices *services, QWidget *parent = nullptr);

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
