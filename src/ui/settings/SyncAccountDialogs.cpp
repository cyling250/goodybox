#include "SyncAccountDialogs.h"

#include "app/AppServices.h"
#include "core/settings/Settings.h"
#include "ui/theming/Motion.h"

#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QVBoxLayout>

namespace goodybox {

namespace {
// 弹窗骨架：标题 + 表单 + 错误行 + 按钮行。错误就地显示（服务端 {"error"}
// 文案直出），提交期间按钮禁用防连点
QDialog *makeShell(QDialog *self, const QString &title, QFormLayout *&form,
                   QLabel *&error, QPushButton *&submit, const QString &submitText)
{
    self->setWindowTitle(title);
    self->setModal(true);
    self->setFixedWidth(400);
    auto *lay = new QVBoxLayout(self);
    form = new QFormLayout;
    form->setLabelAlignment(Qt::AlignRight);
    lay->addLayout(form);
    error = new QLabel(self);
    error->setStyleSheet(QStringLiteral("color:#d93b3b;"));
    error->setWordWrap(true);
    error->hide();
    lay->addWidget(error);
    auto *btnRow = new QHBoxLayout;
    btnRow->addStretch();
    auto *cancel = new QPushButton(QStringLiteral("取消"), self);
    submit = new QPushButton(submitText, self);
    submit->setDefault(true);
    btnRow->addWidget(cancel);
    btnRow->addWidget(submit);
    lay->addLayout(btnRow);
    QObject::connect(cancel, &QPushButton::clicked, self, &QDialog::reject);
    return self;
}

// 提交态翻转（2026-12-11 修「失败后卡提交中」）：不能用内置 "text" property
// 存原文——property("text") 读的是实时文本，busy 改成「提交中…」后恢复时
// 读回来的还是它，永远翻不回去。改存自定义 "idleText"，三张弹窗统一走此函数
void setBusy(QPushButton *submit, bool busy)
{
    submit->setEnabled(!busy);
    if (busy) {
        submit->setProperty("idleText", submit->text());
        submit->setText(QStringLiteral("提交中…"));
    } else {
        submit->setText(submit->property("idleText").toString());
    }
}

// [HTTP <status>] 前缀是调用方 401 判据（SyncModule::isAuthError），不进用户
// 视线：弹窗错误行只展示契约文案本体（协议 §1，如「登录已失效，请重新登录」
// 「邀请码错误」）；无响应体的连接层失败回退通用网络错误提示
QString displayError(const QString &err)
{
    QString text = err;
    if (text.startsWith(QStringLiteral("[HTTP "))) {
        const int close = text.indexOf(QLatin1Char(']'));
        if (close > 0)
            text = text.mid(close + 1).trimmed();
    }
    return text.isEmpty() ? QStringLiteral("网络错误，请检查服务器地址与连接") : text;
}

// 互切链位：「去注册/去登录」——就地保存服务器地址改动（与提交同口径），
// 置切换标志后 reject 关窗，由 runSyncAccountFlow 开下一张
QPushButton *makeSwitchLink(QDialog *self, const QString &text)
{
    auto *link = new QPushButton(text, self);
    link->setFlat(true);
    link->setCursor(Qt::PointingHandCursor);
    link->setStyleSheet(
        QStringLiteral("QPushButton{border:none;color:#4a7dbe;padding:0;text-align:left;}"));
    return link;
}
} // namespace

// ---- 登录 ----

SyncLoginDialog::SyncLoginDialog(AppServices *services, QWidget *parent)
    : QDialog(parent)
    , m_services(services)
{
    QFormLayout *form = nullptr;
    makeShell(this, QStringLiteral("登录 GoodyBox 同步"), form, m_error, m_submit,
              QStringLiteral("登录"));
    m_serverEdit = new QLineEdit(this);
    m_serverEdit->setText(Settings::instance().syncServerUrl());
    m_userEdit = new QLineEdit(this);
    m_userEdit->setText(Settings::instance().syncUsername());
    m_passEdit = new QLineEdit(this);
    m_passEdit->setEchoMode(QLineEdit::Password);
    form->addRow(QStringLiteral("服务器地址："), m_serverEdit);
    form->addRow(QStringLiteral("用户名："), m_userEdit);
    form->addRow(QStringLiteral("密码："), m_passEdit);
    connect(m_submit, &QPushButton::clicked, this, [this] { submit(); });
    // 互切链位：登录 401「用户名或密码错误」的新用户就地转注册（表单仍在，
    // 不必关窗重找入口——yudao LOGIN/REGISTER 状态机精神，弹窗保持两枚）
    auto *switchRow = new QWidget(this);
    auto *switchLay = new QHBoxLayout(switchRow);
    switchLay->setContentsMargins(0, 0, 0, 0);
    switchLay->addStretch();
    auto *toRegister = makeSwitchLink(this, QStringLiteral("没有账号？注册新账号"));
    connect(toRegister, &QPushButton::clicked, this, [this] {
        Settings::instance().setSyncServerUrl(m_serverEdit->text().trimmed());
        m_switchRequested = true;
        reject();
    });
    switchLay->addWidget(toRegister);
    // makeShell 布局：form / error / 按钮行——链位插在按钮行之前
    if (auto *box = qobject_cast<QVBoxLayout *>(layout()))
        box->insertWidget(box->count() - 1, switchRow);
    m_userEdit->setFocus();
}

// T-146 Apple 动效：开窗淡入 360ms 减速（系统减少动态时直入，见 motion::windowIn）
void SyncLoginDialog::showEvent(QShowEvent *event)
{
    QDialog::showEvent(event);
    motion::windowIn(this);
}

void SyncLoginDialog::submit()
{
    if (!m_services || !m_services->syncLogin)
        return;
    const QString user = m_userEdit->text().trimmed();
    const QString pass = m_passEdit->text();
    if (user.isEmpty() || pass.isEmpty()) {
        m_error->setText(QStringLiteral("请填写用户名与密码"));
        m_error->show();
        return;
    }
    // 服务器地址就地可改：写回设置并广播（模块 serverUrl() 从设置读）
    Settings::instance().setSyncServerUrl(m_serverEdit->text().trimmed());
    if (m_services)
        m_services->notifySettingsChanged();
    m_error->hide();
    setBusy(m_submit, true);
    QPointer<QDialog> guard(this);
    m_services->syncLogin(user, pass, [guard, this](const QString &err) {
        if (!guard)
            return;
        setBusy(m_submit, false);
        if (err.isEmpty()) {
            accept();
            return;
        }
        m_error->setText(displayError(err));
        m_error->show();
    });
}

// ---- 注册 ----

SyncRegisterDialog::SyncRegisterDialog(AppServices *services, QWidget *parent)
    : QDialog(parent)
    , m_services(services)
{
    QFormLayout *form = nullptr;
    makeShell(this, QStringLiteral("注册 GoodyBox 同步账号"), form, m_error, m_submit,
              QStringLiteral("注册"));
    m_serverEdit = new QLineEdit(this);
    m_serverEdit->setText(Settings::instance().syncServerUrl());
    m_userEdit = new QLineEdit(this);
    m_passEdit = new QLineEdit(this);
    m_passEdit->setEchoMode(QLineEdit::Password);
    m_inviteEdit = new QLineEdit(this);
    form->addRow(QStringLiteral("服务器地址："), m_serverEdit);
    form->addRow(QStringLiteral("用户名："), m_userEdit);
    form->addRow(QStringLiteral("密码（≥6 位）："), m_passEdit);
    form->addRow(QStringLiteral("邀请码（仅注册需要）："), m_inviteEdit);
    connect(m_submit, &QPushButton::clicked, this, [this] { submit(); });
    auto *switchRow = new QWidget(this);
    auto *switchLay = new QHBoxLayout(switchRow);
    switchLay->setContentsMargins(0, 0, 0, 0);
    switchLay->addStretch();
    auto *toLogin = makeSwitchLink(this, QStringLiteral("已有账号？去登录"));
    connect(toLogin, &QPushButton::clicked, this, [this] {
        Settings::instance().setSyncServerUrl(m_serverEdit->text().trimmed());
        m_switchRequested = true;
        reject();
    });
    switchLay->addWidget(toLogin);
    if (auto *box = qobject_cast<QVBoxLayout *>(layout()))
        box->insertWidget(box->count() - 1, switchRow);
    m_userEdit->setFocus();
}

// T-146 Apple 动效：开窗淡入 360ms 减速（系统减少动态时直入，见 motion::windowIn）
void SyncRegisterDialog::showEvent(QShowEvent *event)
{
    QDialog::showEvent(event);
    motion::windowIn(this);
}

void SyncRegisterDialog::submit()
{
    if (!m_services || !m_services->syncRegister)
        return;
    const QString user = m_userEdit->text().trimmed();
    const QString pass = m_passEdit->text();
    if (user.isEmpty() || pass.isEmpty()) {
        m_error->setText(QStringLiteral("请填写用户名与密码"));
        m_error->show();
        return;
    }
    Settings::instance().setSyncServerUrl(m_serverEdit->text().trimmed());
    if (m_services)
        m_services->notifySettingsChanged();
    m_error->hide();
    setBusy(m_submit, true);
    QPointer<QDialog> guard(this);
    m_services->syncRegister(user, pass, m_inviteEdit->text().trimmed(),
                             [guard, this](const QString &err) {
        if (!guard)
            return;
        setBusy(m_submit, false);
        if (err.isEmpty()) {
            accept(); // 注册即登录（模块侧已写 token）
            return;
        }
        m_error->setText(displayError(err));
        m_error->show();
    });
}

// ---- 账号弹窗流（登录/注册互切循环，学 yudao useLoginState 状态机）----

bool runSyncAccountFlow(AppServices *services, QWidget *parent, bool startRegister)
{
    if (!services)
        return false;
    bool registerMode = startRegister;
    QString carryUser; // 互切随行：已填用户名（密码不随行，两窗各输各的）
    for (;;) {
        if (registerMode) {
            SyncRegisterDialog dlg(services, parent);
            if (!carryUser.isEmpty())
                dlg.setUsername(carryUser);
            if (dlg.exec() == QDialog::Accepted)
                return true; // 注册成功即登录
            if (!dlg.switchRequested())
                return false;
            carryUser = dlg.username();
            registerMode = false;
        } else {
            SyncLoginDialog dlg(services, parent);
            if (!carryUser.isEmpty())
                dlg.setUsername(carryUser);
            if (dlg.exec() == QDialog::Accepted)
                return true;
            if (!dlg.switchRequested())
                return false;
            carryUser = dlg.username();
            registerMode = true;
        }
    }
}

// ---- 改密 ----

SyncPasswordDialog::SyncPasswordDialog(AppServices *services, QWidget *parent)
    : QDialog(parent)
    , m_services(services)
{
    QFormLayout *form = nullptr;
    makeShell(this, QStringLiteral("修改密码"), form, m_error, m_submit,
              QStringLiteral("修改"));
    m_oldEdit = new QLineEdit(this);
    m_oldEdit->setEchoMode(QLineEdit::Password);
    m_newEdit = new QLineEdit(this);
    m_newEdit->setEchoMode(QLineEdit::Password);
    m_confirmEdit = new QLineEdit(this);
    m_confirmEdit->setEchoMode(QLineEdit::Password);
    form->addRow(QStringLiteral("旧密码："), m_oldEdit);
    form->addRow(QStringLiteral("新密码（≥6 位）："), m_newEdit);
    form->addRow(QStringLiteral("确认新密码："), m_confirmEdit);
    connect(m_submit, &QPushButton::clicked, this, [this] { submit(); });
    m_oldEdit->setFocus();
}

// T-146 Apple 动效：开窗淡入 360ms 减速（系统减少动态时直入，见 motion::windowIn）
void SyncPasswordDialog::showEvent(QShowEvent *event)
{
    QDialog::showEvent(event);
    motion::windowIn(this);
}

void SyncPasswordDialog::submit()
{
    if (!m_services || !m_services->syncChangePassword)
        return;
    const QString oldPass = m_oldEdit->text();
    const QString newPass = m_newEdit->text();
    if (oldPass.isEmpty() || newPass.isEmpty()) {
        m_error->setText(QStringLiteral("请填写旧密码与新密码"));
        m_error->show();
        return;
    }
    if (newPass.length() < 6) {
        m_error->setText(QStringLiteral("新密码至少 6 位"));
        m_error->show();
        return;
    }
    if (newPass != m_confirmEdit->text()) {
        m_error->setText(QStringLiteral("两次输入的新密码不一致"));
        m_error->show();
        return;
    }
    m_error->hide();
    setBusy(m_submit, true);
    QPointer<QDialog> guard(this);
    m_services->syncChangePassword(oldPass, newPass, [guard, this](const QString &err) {
        if (!guard)
            return;
        setBusy(m_submit, false);
        if (err.isEmpty()) {
            accept(); // token 已换发（模块侧写入 ini）
            return;
        }
        m_error->setText(displayError(err)); // 服务端契约文案（如「旧密码错误」）
        m_error->show();
    });
}

} // namespace goodybox
