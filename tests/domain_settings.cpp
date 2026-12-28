// ============================================================
// 域逻辑单元测试：设置读写与五组热键矩阵
// （自 domain_tests.cpp @ e3a41d3 机械拆分：槽体与注释原文搬移，未改逻辑）
// ============================================================
#include "test_common.h"

#include "core/hotkey/HotKeyNames.h"
#include "core/hotkey/GlobalHotKey.h" // D3：修饰键归一/冲突/重复抽纯决策直测
#include "core/settings/Settings.h"

class SettingsTests : public QObject
{
    Q_OBJECT

private slots:
    // ---- HotKeyNames ----
    void hotkey_display_names()
    {
        QCOMPARE(hotKeyDisplayName(0x70), QStringLiteral("F1"));
        QCOMPARE(hotKeyDisplayName(0x87), QStringLiteral("F24"));
        QCOMPARE(hotKeyDisplayName(0x58), QStringLiteral("X"));
        QCOMPARE(hotKeyDisplayName(0x31), QStringLiteral("1"));
        // 修饰键顺序固定 Ctrl+Alt+Shift+Win（与划词热键文案一致）
        QCOMPARE(hotKeyDisplayName(0x58, 0x2 | 0x1 | 0x4),
                 QStringLiteral("Ctrl+Alt+Shift+X"));
        QCOMPARE(hotKeyDisplayName(0x21, 0x4), QStringLiteral("Shift+PageUp"));
        QCOMPARE(hotKeyDisplayName(0x61), QStringLiteral("Num1"));
        // 未知键回退十六进制码
        QCOMPARE(hotKeyDisplayName(0xAB), QStringLiteral("0xAB"));
    }
    // ---- Settings：注入式实例读写与非法值回退 ----
    void settings_injected_roundtrip()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Settings s(dir.filePath("test.ini"));

        s.setCaptureHotKeyVk(0x71); // F2
        QCOMPARE(s.captureHotKeyVk(), quint32(0x71));
        // 非法值（0 / 越界）读取时回退默认 F1——否则 vk=0 会传进 RegisterHotKey
        s.setCaptureHotKeyVk(0);
        QCOMPARE(s.captureHotKeyVk(), quint32(0x70));
        s.setCaptureHotKeyVk(0xFFFF);
        QCOMPARE(s.captureHotKeyVk(), quint32(0x70));

        // 划词热键同规则（默认 Ctrl+T，T-097 批注改版）
        s.setSelectionTranslateHotKey(0x59 /* Y */, 0x0002);
        QCOMPARE(s.selectionTranslateHotKeyVk(), quint32(0x59));
        s.setSelectionTranslateHotKey(0, 0x0002);
        QCOMPARE(s.selectionTranslateHotKeyVk(), quint32(0x54));

        // 持久化：同路径重新打开读到已保存值（T-120 起 apiBaseUrl() 优先读
        // GAH config.json provider 节，会遮住注入实例的 INI 往返——INI 语义
        // 改用 Raw 口径断言；apiBaseUrl() 的 config 优先由智能体设置链路消费）
        s.setApiBaseUrl(QStringLiteral("https://example.com/v1"));
        Settings s2(dir.filePath("test.ini"));
        QCOMPARE(s2.apiBaseUrlRaw(), QStringLiteral("https://example.com/v1"));
    }

    void settings_hotkey_modifiers_validated()
    {
        // 修饰键合法性校验（R3 #13；T-097 起有设置 UI，ini 手改仍需读侧兜底）：
        // 只认 MOD_ALT|MOD_CONTROL|MOD_SHIFT|MOD_WIN 的非零组合，
        // 0（无修饰键全局吞键）与含未知位回退默认
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Settings s(dir.filePath("test_mod.ini"));

        s.setSelectionTranslateHotKey(0x54, 0x0002);
        QCOMPARE(s.selectionTranslateHotKeyModifiers(), quint32(0x0002));
        s.setSelectionTranslateHotKey(0x54, 0);
        QCOMPARE(s.selectionTranslateHotKeyModifiers(), quint32(0x0002));
        s.setSelectionTranslateHotKey(0x54, 0x10 /* 未知位 */);
        QCOMPARE(s.selectionTranslateHotKeyModifiers(), quint32(0x0002));

    }
    // ---- Settings：monitor/* 键读写与钳制 ----
    void settings_monitor_keys()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString ini = dir.filePath("settings_monitor.ini");
        {
            Settings s(ini);
            QVERIFY(!s.monitorEnabled()); // 默认关闭
            s.setMonitorEnabled(true);
            s.setMonitorIdleThresholdSec(5);  // 低于下限 → 钳到 10
            s.setMonitorRetentionDays(99999); // 超上限 → 钳到 3650
            s.setMonitorOcrSnapshot(true);
        }
        Settings s(ini);
        QVERIFY(s.monitorEnabled());
        QCOMPARE(s.monitorIdleThresholdSec(), 10);
        QCOMPARE(s.monitorRetentionDays(), 3650);
        QVERIFY(s.monitorOcrSnapshot());
    }
    // ---- Settings：更多非法值回退 / 钳制 / 术语对平行表 ----
    void settings_more_fallbacks_and_clamps()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString ini = dir.filePath("settings_more.ini");
        Settings s(ini);

        // 术语对：空对在写入侧剔除，平行表不串位
        const QList<Settings::TermPair> terms{
            {QStringLiteral("GPU"), QStringLiteral("显卡")},
            {QString(), QStringLiteral("空源")},
            {QStringLiteral("空译"), QString()},
            {QStringLiteral("LLM"), QStringLiteral("大模型")}};
        s.setTranslateTerms(terms);
        const QList<Settings::TermPair> back = s.translateTerms();
        QCOMPARE(back.size(), 2);
        QCOMPARE(back.at(0).first, QStringLiteral("GPU"));
        QCOMPARE(back.at(0).second, QStringLiteral("显卡"));
        QCOMPARE(back.at(1).first, QStringLiteral("LLM"));
        QCOMPARE(back.at(1).second, QStringLiteral("大模型"));
    }
    // ---- T-097：热键设置存取（默认值/往返/非法回退，注入式独立实例） ----
    void hotkey_settings_roundtrip()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Settings s(dir.path() + QStringLiteral("/hotkey.ini"));
        // 默认值五键齐（capture F1 / pin F3 / 划词 Ctrl+T /
        // dsh Ctrl+G / search Ctrl+Q）
        QCOMPARE(s.captureHotKeyVk(), 0x70u);
        QCOMPARE(s.captureHotKeyModifiers(), 0u);
        QCOMPARE(s.pinHotKeyVk(), 0x72u);
        QCOMPARE(s.pinHotKeyModifiers(), 0u);
        QCOMPARE(s.selectionTranslateHotKeyVk(), 0x54u);
        QCOMPARE(s.selectionTranslateHotKeyModifiers(), 0x0002u);
        QCOMPARE(s.dshHotKeyVk(), 0x47u);
        QCOMPARE(s.dshHotKeyModifiers(), 0x0002u);
        QCOMPARE(s.searchHotKeyVk(), 0x51u);
        QCOMPARE(s.searchHotKeyModifiers(), 0x0002u);
        // 往返
        s.setPinHotKey(0x42, 0x0003);
        QCOMPARE(s.pinHotKeyVk(), 0x42u);
        QCOMPARE(s.pinHotKeyModifiers(), 0x0003u);
        s.setSearchHotKey(0x52, 0x0002);
        QCOMPARE(s.searchHotKeyVk(), 0x52u);
        QCOMPARE(s.searchHotKeyModifiers(), 0x0002u);
        s.setCaptureHotKeyModifiers(0x0001);
        QCOMPARE(s.captureHotKeyModifiers(), 0x0001u);
        // 修饰键合法性（validHotkeyModifiers：非 0 且低 4 位之外无未知位）：
        // 0 与含未知位都回退默认——防手改 ini 写出全局吞键的裸字母
        s.setSearchHotKey(0x52, 0);
        QCOMPARE(s.searchHotKeyModifiers(), 0x0002u);
        s.setDshHotKey(0x48, 0x00FF);
        QCOMPARE(s.dshHotKeyModifiers(), 0x0002u);
        // vk 越界回退默认
        s.setPinHotKey(0x00FF, 0);
        QCOMPARE(s.pinHotKeyVk(), 0x72u);
    }
    // 守护五组全局热键的默认值/合法往返/非法回退矩阵（数据驱动循环，读侧
    // 校验口径见 Settings.cpp validHotkeyModifiers；setter 照写 INI、getter
    // 兜底，同一实例即可验证）
    void settings_hotkey_groups_matrix()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Settings s(dir.path() + QStringLiteral("/x.ini"));

        struct Group
        {
            const char *name;
            quint32 defVk, defMod;
            std::function<quint32(const Settings &)> vk, mod;
            std::function<void(Settings &, quint32, quint32)> set;
        };
        const Group groups[] = {
            {"capture", 0x70, 0x0000,
             [](const Settings &s) { return s.captureHotKeyVk(); },
             [](const Settings &s) { return s.captureHotKeyModifiers(); },
             [](Settings &s, quint32 vk, quint32 mod) {
                 s.setCaptureHotKeyVk(vk);
                 s.setCaptureHotKeyModifiers(mod);
             }},
            {"pin", 0x72, 0x0000,
             [](const Settings &s) { return s.pinHotKeyVk(); },
             [](const Settings &s) { return s.pinHotKeyModifiers(); },
             [](Settings &s, quint32 vk, quint32 mod) { s.setPinHotKey(vk, mod); }},
            {"selectionTranslate", 0x54, 0x0002,
             [](const Settings &s) { return s.selectionTranslateHotKeyVk(); },
             [](const Settings &s) { return s.selectionTranslateHotKeyModifiers(); },
             [](Settings &s, quint32 vk, quint32 mod) {
                 s.setSelectionTranslateHotKey(vk, mod);
             }},
            {"dsh", 0x47, 0x0002,
             [](const Settings &s) { return s.dshHotKeyVk(); },
             [](const Settings &s) { return s.dshHotKeyModifiers(); },
             [](Settings &s, quint32 vk, quint32 mod) { s.setDshHotKey(vk, mod); }},
            {"search", 0x51, 0x0002,
             [](const Settings &s) { return s.searchHotKeyVk(); },
             [](const Settings &s) { return s.searchHotKeyModifiers(); },
             [](Settings &s, quint32 vk, quint32 mod) { s.setSearchHotKey(vk, mod); }},
        };

        for (const Group &g : groups) {
            // 默认 vk 与默认修饰键
            QCOMPARE(g.vk(s), g.defVk);
            QCOMPARE(g.mod(s), g.defMod);
            // set 合法值后 get 回读一致
            g.set(s, 0x74 /* F5 */, 0x0005 /* ALT|SHIFT */);
            QCOMPARE(g.vk(s), quint32(0x74));
            QCOMPARE(g.mod(s), quint32(0x0005));
            // vk=0 与 vk=0xFF 越界 → 回退默认 vk（INI 照写，读侧兜底）
            g.set(s, 0, 0x0005);
            QCOMPARE(g.vk(s), g.defVk);
            QCOMPARE(g.mod(s), quint32(0x0005)); // 合法 mod 不受牵连
            g.set(s, 0xFF, 0x0005);
            QCOMPARE(g.vk(s), g.defVk);
            // mod=0x10（未知位）与 mod=0xFF → 回退默认 mod
            g.set(s, 0x74, 0x10);
            QCOMPARE(g.mod(s), g.defMod);
            g.set(s, 0x74, 0xFF);
            QCOMPARE(g.mod(s), g.defMod);
        }
    }

    // ============================================================
    // ---- D3 测试保护网：GlobalHotKey 抽纯决策（Win32 注册/钩子本体不测，
    //      维持人工口径；只测抽出的判定函数） ----
    // ============================================================

    // 注册侧修饰键归一矩阵：入参组合一律追加 MOD_NOREPEAT(0x4000)（按住
    // 不放不重发 WM_HOTKEY）；Entry 存原始组合，冲突比较与文案取位不受影响
    void hotkey_register_modifiers_norepeat_matrix()
    {
        QCOMPARE(hotkeyRegisterModifiers(0), quint32(0x4000));   // 裸键同样归一
        QCOMPARE(hotkeyRegisterModifiers(0x1), quint32(0x4001)); // MOD_SHIFT
        QCOMPARE(hotkeyRegisterModifiers(0x2), quint32(0x4002)); // MOD_CONTROL
        QCOMPARE(hotkeyRegisterModifiers(0x4), quint32(0x4004)); // MOD_ALT
        QCOMPARE(hotkeyRegisterModifiers(0x8), quint32(0x4008)); // MOD_WIN
        QCOMPARE(hotkeyRegisterModifiers(0x7), quint32(0x4007)); // 组合追加不吞位
    }

    // 同键冲突拒绝判定（R5-D2）：既有在册绑定中同 vk+同组合、不同 id → 冲突；
    // 同 id 自身、未在册失败占位、vk 或组合任一不同 → 不冲突
    void hotkey_inprocess_conflict_matrix()
    {
        const QVector<HotKeyBinding> bindings = {
            {1, 0x70, 0x0000, true},  // capture F1 裸键在册
            {2, 0x54, 0x0002, true},  // 划词 Ctrl+T 在册
            {3, 0x72, 0x0000, false}, // pin 失败占位（未在册）
        };
        QVERIFY(hotkeyInProcessConflict(bindings, 9, 0x70, 0x0000));
        QVERIFY(hotkeyInProcessConflict(bindings, 9, 0x54, 0x0002));
        // 同 id：自身重注册不算冲突（重注册路径由 registerKey 早退拦截）
        QVERIFY(!hotkeyInProcessConflict(bindings, 1, 0x70, 0x0000));
        // 未在册占位允许重试注册，不构成冲突
        QVERIFY(!hotkeyInProcessConflict(bindings, 9, 0x72, 0x0000));
        // vk / 修饰键任一不同 → 不冲突
        QVERIFY(!hotkeyInProcessConflict(bindings, 9, 0x71, 0x0000));
        QVERIFY(!hotkeyInProcessConflict(bindings, 9, 0x70, 0x0001));
        QVERIFY(!hotkeyInProcessConflict(bindings, 9, 0x54, 0x0003));
        // 空表无冲突
        QVERIFY(!hotkeyInProcessConflict({}, 9, 0x70, 0x0000));
    }

    // 优先级钩子两项判定：修饰键实时态与注册要求严格相等（要求的必须在场，
    // 没要求的必须不在场）+ 自动重复识别（held 且 <2s；恰 2s 与陈旧 held
    // 视为新按；tick 回绕按无符号差保持原语义）
    void hotkey_live_match_and_autorepeat_matrix()
    {
        // 严格相等矩阵（0x1=Shift 0x2=Ctrl 0x4=Alt 0x8=Win）
        QVERIFY(hotkeyModifiersLiveMatch(0x0, false, false, false, false)); // 裸键要求全无
        QVERIFY(!hotkeyModifiersLiveMatch(0x0, true, false, false, false)); // 多按 Shift 不命中裸键
        QVERIFY(hotkeyModifiersLiveMatch(0x1, true, false, false, false));  // Shift+F1
        QVERIFY(!hotkeyModifiersLiveMatch(0x1, false, false, false, false)); // 缺 Shift 不命中
        QVERIFY(!hotkeyModifiersLiveMatch(0x1, true, true, false, false));  // 多按 Ctrl 不命中
        QVERIFY(hotkeyModifiersLiveMatch(0x3, true, true, false, false));   // Ctrl+Shift
        QVERIFY(hotkeyModifiersLiveMatch(0xF, true, true, true, true));     // 全修饰
        QVERIFY(!hotkeyModifiersLiveMatch(0xF, true, true, true, false));
        QVERIFY(hotkeyModifiersLiveMatch(0x8, false, false, false, true));  // Win 键
        // 自动重复识别
        QVERIFY(hotkeyPriorityAutoRepeat(true, 1000, 1500));
        QVERIFY(hotkeyPriorityAutoRepeat(true, 1000, 2999)); // 2s 宽限内
        QVERIFY(!hotkeyPriorityAutoRepeat(true, 1000, 3000)); // 恰 2s：陈旧 held → 新按
        QVERIFY(!hotkeyPriorityAutoRepeat(false, 1000, 1500)); // 未 held 永不判重复
        // tick 回绕（DWORD 溢出）：无符号差为正小值 → 仍判重复
        QVERIFY(hotkeyPriorityAutoRepeat(true, 0xFFFFFFF0u, 100));
    }
};

int runSettingsTests(int argc, char *argv[])
{
    SettingsTests test;
    return QTest::qExec(&test, argc, argv);
}

#include "domain_settings.moc"
