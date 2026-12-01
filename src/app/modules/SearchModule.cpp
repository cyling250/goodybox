#include "SearchModule.h"

#include <QCoreApplication>
#include <QTimer>

#include "../AppServices.h"
#include "core/paths/Paths.h"
#include "core/search/SearchEngine.h"
#include "ui/search/SearchWindow.h"

namespace poptools {

SearchModule::SearchModule(QObject *parent)
    : QObject(parent)
{
}

void SearchModule::init(AppServices &services)
{
    m_services = &services;

    // 唤起热键：Alt+Q（用户拍板；MOD_ALT=0x0001, VK_Q=0x51）。回调在热键
    // 原生事件过滤器栈中直发——GUI 操作延迟到事件循环（DshModule 同款）
    constexpr quint32 kSearchHotKeyVk = 0x51;     // Q
    constexpr quint32 kSearchHotKeyMods = 0x0001; // MOD_ALT
    services.registerHotKey(kSearchHotKeyVk, kSearchHotKeyMods, [this] {
        QTimer::singleShot(0, QCoreApplication::instance(),
                           [this] { toggleWindow(); });
    });

    // 托盘入口（可发现性；托盘菜单顺序 = 模块注册顺序）
    services.addTrayAction(QStringLiteral("全局文件搜索 (Alt+Q)"),
                           [this] { toggleWindow(); });

    // 引擎：快照目录主线程取好传入（Paths 仅主线程安全的口径）；索引在
    // worker 线程后台建立，不阻塞启动（首建十几秒，其后快照秒加载）
    m_engine = new SearchEngine(this);
    m_engine->start(Paths::searchIndexDir());

    m_window = new SearchWindow(m_engine);
}

void SearchModule::shutdown()
{
    // worker 线程必须先收口（引擎析构兜底二次调用幂等）；窗口随后销毁
    if (m_engine) {
        m_engine->stop();
        m_engine->deleteLater();
        m_engine = nullptr;
    }
    if (m_window) {
        m_window->deleteLater();
        m_window = nullptr;
    }
    m_services = nullptr; // 热键随 GlobalHotKey 析构注销；托盘项随应用退出
}

void SearchModule::toggleWindow()
{
    if (m_window)
        m_window->togglePopup();
}

} // namespace poptools
