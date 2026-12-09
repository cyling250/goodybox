#include "SyncAccountDialogs.h"

#include "app/AppServices.h"
#include "core/settings/Settings.h"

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

void setBusy(QPushButton *submit, bool busy)
{
    submit->setEnabled(!busy);
    submit->setText(busy ? QStringLiteral("提交中…") : submit->property("text").toString());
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
    m_userEdit->setFocus();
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
    m_submit->setProperty("text", m_submit->text());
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
        m_error->setText(err);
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
    form->addRow(QStringLiteral("邀请码："), m_inviteEdit);
    connect(m_submit, &QPushButton::clicked, this, [this] { submit(); });
    m_userEdit->setFocus();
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
        m_error->setText(err);
        m_error->show();
    });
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
        m_error->setText(err);
        m_error->show();
    });
}

} // namespace goodybox
