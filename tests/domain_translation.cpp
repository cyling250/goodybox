// ============================================================
// 域逻辑单元测试：语言映射 / 翻译辅助与 <think> 清洗 / 更新版本比较
// （自 domain_tests.cpp @ e3a41d3 机械拆分：槽体与注释原文搬移，未改逻辑）
// ============================================================
#include "test_common.h"

#include "core/update/UpdateChecker.h"
#include "core/update/UpdateDownloader.h" // 批1：下载收尾判定纯函数直测
#include "core/translation/Languages.h"
#include "core/translation/Translator.h"
#include "core/translation/SelectionTranslator.h" // 批 R3-3：decidePoll 纯函数直测

class TranslationTests : public QObject
{
    Q_OBJECT

private slots:
    // ---- Languages ----
    void languages_round_trip()
    {
        const QStringList displays = languageDisplays();
        QVERIFY(displays.size() >= 9);
        for (const QString &display : displays)
            QCOMPARE(langCodeToDisplay(displayToLangCode(display)), display);
    }

    void languages_unknown_passthrough()
    {
        // 无法识别的显示名原样返回（兼容自定义语言代码）
        QCOMPARE(displayToLangCode(QStringLiteral(" pt ")), QStringLiteral("pt"));
        QCOMPARE(langCodeToDisplay(QStringLiteral("pt")), QStringLiteral("pt"));
    }
    // ---- Translator 内联辅助 ----
    void api_base_url_normalize()
    {
        QCOMPARE(normalizeApiBaseUrl(QStringLiteral(" https://api.x.com/v1/ ")),
                 QStringLiteral("https://api.x.com/v1"));
        QCOMPARE(normalizeApiBaseUrl(QStringLiteral("https://h///")),
                 QStringLiteral("https://h"));
        QCOMPARE(normalizeApiBaseUrl(QStringLiteral("  ")), QString());
    }

    void api_format_and_endpoint()
    {
        // 设置存储值 → 枚举，未知值回退 OpenAI
        QCOMPARE(apiFormatFromSetting(QStringLiteral("anthropic")), ApiFormat::Anthropic);
        QCOMPARE(apiFormatFromSetting(QStringLiteral("openai")), ApiFormat::OpenAI);
        QCOMPARE(apiFormatFromSetting(QString()), ApiFormat::OpenAI);

        const QString base = QStringLiteral("https://api.x.com");
        QCOMPARE(apiEndpointPath(ApiFormat::OpenAI, base),
                 QStringLiteral("/chat/completions"));
        // Anthropic：兼容服务常挂 …/anthropic 前缀
        QCOMPARE(apiEndpointPath(ApiFormat::Anthropic,
                                 QStringLiteral("https://api.deepseek.com/anthropic")),
                 QStringLiteral("/v1/messages"));
        // base 已以 /v1 结尾时不重复追加
        QCOMPARE(apiEndpointPath(ApiFormat::Anthropic, QStringLiteral("https://x.com/v1")),
                 QStringLiteral("/messages"));
    }

    // ---- Translator 请求体构造（双协议纯函数，单一实现源） ----
    void translator_build_request_body()
    {
        // OpenAI：messages = [system, user]，thinking 字段随 disableThinking 取舍
        const QJsonObject o = QJsonDocument::fromJson(
            buildTranslateRequestBody(ApiFormat::OpenAI, "m1", "SYS", "TEXT", true)).object();
        QCOMPARE(o.value("model").toString(), QStringLiteral("m1"));
        QCOMPARE(o.value("messages").toArray().size(), 2);
        QCOMPARE(o.value("messages").toArray()[0].toObject().value("role").toString(),
                 QStringLiteral("system"));
        QCOMPARE(o.value("messages").toArray()[1].toObject().value("content").toString(),
                 QStringLiteral("TEXT"));
        QVERIFY(o.contains("thinking"));

        const QJsonObject o2 = QJsonDocument::fromJson(
            buildTranslateRequestBody(ApiFormat::OpenAI, "m1", "SYS", "T", false)).object();
        QVERIFY(!o2.contains("thinking"));

        // Anthropic：system 独立于 messages、max_tokens 必填、messages 只有 user
        const QJsonObject a = QJsonDocument::fromJson(
            buildTranslateRequestBody(ApiFormat::Anthropic, "m2", "SYS", "TEXT", true)).object();
        QCOMPARE(a.value("system").toString(), QStringLiteral("SYS"));
        QCOMPARE(a.value("max_tokens").toInt(), 8192);
        QCOMPARE(a.value("messages").toArray().size(), 1);
        QVERIFY(a.contains("thinking"));

        const QJsonObject a2 = QJsonDocument::fromJson(
            buildTranslateRequestBody(ApiFormat::Anthropic, "m2", "SYS", "T", false)).object();
        QVERIFY(!a2.contains("thinking"));
    }

    // ---- Translator 动作提示词（翻译 / 解释 / 总结 / 改写） ----
    void translator_action_prompts()
    {
        // 翻译（OCR 来源）：保留 from→to 指令与 OCR 容错说明
        const QString tr = translateActionPrompt(LlmAction::Translate, "en", "zh", true);
        QVERIFY(tr.contains("Translate"));
        QVERIFY(tr.contains("OCR"));
        QVERIFY(tr.contains("Chinese"));
        // 解释 / 总结：输出语言 = 目标语言
        QVERIFY(translateActionPrompt(LlmAction::Explain, "auto", "zh", false).contains("Chinese"));
        QVERIFY(translateActionPrompt(LlmAction::Summarize, "auto", "en", false).contains("English"));
        // 改写：保持原文语言
        QVERIFY(translateActionPrompt(LlmAction::Rewrite, "en", "zh", false)
                    .contains("original language"));
        // 动作键往返 + 未知键回退翻译 + 下拉项数量
        QCOMPARE(llmActionKey(llmActionFromKey(QStringLiteral("rewrite"))),
                 QStringLiteral("rewrite"));
        QVERIFY(llmActionFromKey(QStringLiteral("bogus")) == LlmAction::Translate);
        QCOMPARE(llmActionNames().size(), 4);
    }

    // ---- Translator <think> 思维链兜底清洗（抽取的纯函数 stripThinkChain） ----
    void translator_think_absent_passthrough()
    {
        // 无 think 标签：原样返回（含空串）
        QCOMPARE(stripThinkChain(QStringLiteral("Hello world")), QStringLiteral("Hello world"));
        QCOMPARE(stripThinkChain(QStringLiteral("a < b 但没有 think 标签")),
                 QStringLiteral("a < b 但没有 think 标签"));
        QVERIFY(stripThinkChain(QString()).isEmpty());
    }

    void translator_think_complete_block_stripped()
    {
        // 完整 <think>…</think>：取闭合标签之后的正文
        QCOMPARE(stripThinkChain(QStringLiteral("<think>推理过程</think>答案")),
                 QStringLiteral("答案"));
        // 空 think 块（<think></think>）同样剥离
        QCOMPARE(stripThinkChain(QStringLiteral("<think></think>结果")),
                 QStringLiteral("结果"));
    }

    void translator_think_multi_and_nested()
    {
        // 多段 think：取最后一个闭合标签之后（lastIndexOf 语义），段间正文一并丢弃
        QCOMPARE(stripThinkChain(QStringLiteral("<think>a</think>中间<think>b</think>结尾")),
                 QStringLiteral("结尾"));
        // 嵌套形态：内层闭合不算数，仍取最后一个 </think> 之后
        QCOMPARE(stripThinkChain(QStringLiteral("<think>a<think>b</think>c</think>d")),
                 QStringLiteral("d"));
        // 只有闭合标签（无开标签）也取其后正文
        QCOMPARE(stripThinkChain(QStringLiteral("a</think>b")), QStringLiteral("b"));
    }

    void translator_think_unclosed_truncated()
    {
        // 半截标签（流式截断态）：只有 <think> 无闭合 → 原逻辑视为空结果
        QVERIFY(stripThinkChain(QStringLiteral("前言<think>只写了一半")).isEmpty());
        QVERIFY(stripThinkChain(QStringLiteral("<think>")).isEmpty());
        // 闭合标签后无正文：同样空结果（调用方按"API 返回空结果"报错）
        QVERIFY(stripThinkChain(QStringLiteral("<think>r</think>")).isEmpty());
    }

    void translator_think_whitespace_and_case()
    {
        // 不做 trim：剥离后的空白原样保留，去空白由调用方（onReplyFinished）负责
        QCOMPARE(stripThinkChain(QStringLiteral("<think>r</think>  答案  ")),
                 QStringLiteral("  答案  "));
        // 标签匹配大小写敏感：大写 <THINK> 形态不识别，原样保留
        QCOMPARE(stripThinkChain(QStringLiteral("<THINK>x</THINK>答案")),
                 QStringLiteral("<THINK>x</THINK>答案"));
    }

    // ---- UpdateChecker 版本比较与安装包直链筛选（抽取的纯函数） ----
    void update_version_higher_detected()
    {
        // 更高版本：普通三段 / "v" 前缀容错 / 段数差补 0
        QVERIFY(isNewerThan(QStringLiteral("0.6.0"), QStringLiteral("0.5.2")));
        QVERIFY(isNewerThan(QStringLiteral("v0.6.0"), QStringLiteral("0.5.2")));
        QVERIFY(isNewerThan(QStringLiteral("0.5"), QStringLiteral("0.4.9")));
        QVERIFY(isNewerThan(QStringLiteral("1.0.0"), QStringLiteral("0.9.9")));
        // 主版本相同比次版本、次版本相同比补丁
        QVERIFY(isNewerThan(QStringLiteral("0.5.10"), QStringLiteral("0.5.9")));
        QVERIFY(isNewerThan(QStringLiteral("0.6"), QStringLiteral("0.5.99")));
    }

    void update_version_equal_or_lower_ignored()
    {
        QVERIFY(!isNewerThan(QStringLiteral("0.5.2"), QStringLiteral("0.5.2")));   // 相等
        QVERIFY(!isNewerThan(QStringLiteral("v0.5.2"), QStringLiteral("0.5.2"))); // 前缀归一后相等
        QVERIFY(!isNewerThan(QStringLiteral("0.5.1"), QStringLiteral("0.5.2")));  // 更低
        QVERIFY(!isNewerThan(QStringLiteral("0.4"), QStringLiteral("0.5.2")));   // 更低（段数差）
        QVERIFY(!isNewerThan(QStringLiteral("0.5.1.9"), QStringLiteral("0.5.2"))); // 段数多但更低
    }

    void update_version_malformed_not_newer()
    {
        // 解析失败（预发布标签/非数字段/空串）→ 一律不比当前新（宁可不提示不误报）
        QVERIFY(!isNewerThan(QStringLiteral("0.6.0-beta.1"), QStringLiteral("0.5.2")));
        QVERIFY(!isNewerThan(QStringLiteral("release"), QStringLiteral("0.5.2")));
        QVERIFY(!isNewerThan(QStringLiteral("0.6.x"), QStringLiteral("0.5.2")));
        QVERIFY(!isNewerThan(QString(), QStringLiteral("0.5.2")));
        QVERIFY(!isNewerThan(QStringLiteral("0.6.0"), QString())); // 当前版本解析失败同样不报
        QVERIFY(!isNewerThan(QString(), QString()));
    }

    void update_installer_url_from_assets()
    {
        // assets 命中 GoodyBox-Setup-*.exe → 返回首个命中的 API 资产端点 url
        //（私有仓下 web 直链 browser_download_url 对 fine-grained token 拒收，
        // API 端点 octet-stream 公开/私有双通，2026-12-11 实证）
        QJsonArray assets;
        assets.append(QJsonObject{
            {"name", QStringLiteral("GoodyBox-Setup-0.6.0.exe")},
            {"url", QStringLiteral("https://api.github.com/repos/x/y/releases/assets/1")}});
        assets.append(QJsonObject{{"name", QStringLiteral("Source code (zip)")}});
        QCOMPARE(installerUrlFromAssets(assets),
                 QStringLiteral("https://api.github.com/repos/x/y/releases/assets/1"));

        // 非 Setup 资产（源码包/校验文件）不命中
        QJsonArray nonSetup;
        nonSetup.append(QJsonObject{{"name", QStringLiteral("goodybox-0.6.0.zip")},
                                    {"url", QStringLiteral("https://api.github.com/repos/x/y/releases/assets/2")}});
        QVERIFY(installerUrlFromAssets(nonSetup).isEmpty());

        // 无 assets / 有资产但缺 url → 空（上层仅提示跳转下载页）
        QVERIFY(installerUrlFromAssets(QJsonArray{}).isEmpty());
        QJsonArray noUrl;
        noUrl.append(QJsonObject{{"name", QStringLiteral("GoodyBox-Setup-1.exe")}});
        QVERIFY(installerUrlFromAssets(noUrl).isEmpty());

        // 首个资产不匹配时继续向后找；匹配大小写不敏感
        QJsonArray later;
        later.append(QJsonObject{{"name", QStringLiteral("SHA256SUMS")}});
        later.append(QJsonObject{{"name", QStringLiteral("goodybox-setup-0.7.0.exe")},
                                 {"url", QStringLiteral("https://api.github.com/repos/x/y/releases/assets/3")}});
        QCOMPARE(installerUrlFromAssets(later),
                 QStringLiteral("https://api.github.com/repos/x/y/releases/assets/3"));
    }

    // ---- T2 翻译响应正文提取（Translator::extractContent，双协议） ----
    void translator_extract_content()
    {
        // OpenAI 兼容：choices[0].message.content 命中
        QCOMPARE(goodybox::Translator::extractContent(
                     ApiFormat::OpenAI,
                     QStringLiteral("{\"choices\":[{\"message\":{\"role\":\"assistant\","
                                    "\"content\":\"hello world\"}}]}").toUtf8()),
                 QStringLiteral("hello world"));
        // 缺 choices → 空串（调用方按「API 返回空结果」处理——口径不变）
        QVERIFY(goodybox::Translator::extractContent(
                    ApiFormat::OpenAI,
                    QStringLiteral("{\"error\":{\"message\":\"boom\"}}").toUtf8()).isEmpty());
        // choices 空数组 / content 非字符串（对象形态）→ 空串
        QVERIFY(goodybox::Translator::extractContent(
                    ApiFormat::OpenAI,
                    QStringLiteral("{\"choices\":[]}").toUtf8()).isEmpty());
        QVERIFY(goodybox::Translator::extractContent(
                    ApiFormat::OpenAI,
                    QStringLiteral("{\"choices\":[{\"message\":{\"content\":{\"a\":1}}}]}")
                        .toUtf8()).isEmpty());
        // 非法报文 → 空串（正常路径由调用方先行解析报「响应解析失败」，此处锁兜底口径）
        QVERIFY(goodybox::Translator::extractContent(ApiFormat::OpenAI, QByteArray("not json"))
                    .isEmpty());

        // Anthropic：content[] 混合块只拼 type=="text"（thinking 块忽略、顺序拼接）
        QCOMPARE(goodybox::Translator::extractContent(
                     ApiFormat::Anthropic,
                     QStringLiteral("{\"content\":["
                                    "{\"type\":\"thinking\",\"thinking\":\"暗自琢磨\"},"
                                    "{\"type\":\"text\",\"text\":\"part1\"},"
                                    "{\"type\":\"text\",\"text\":\"part2\"}]}").toUtf8()),
                 QStringLiteral("part1part2"));
        // 缺 content → 空串
        QVERIFY(goodybox::Translator::extractContent(
                    ApiFormat::Anthropic,
                    QStringLiteral("{\"role\":\"assistant\",\"stop_reason\":\"end_turn\"}")
                        .toUtf8()).isEmpty());
        // content 为字符串（结构不符，块数组口径）→ 空串
        QVERIFY(goodybox::Translator::extractContent(
                    ApiFormat::Anthropic,
                    QStringLiteral("{\"content\":\"plain\"}").toUtf8()).isEmpty());
    }

    // ---- T3 划词轮询决策（SelectionTranslator::decidePoll，全判定值矩阵） ----
    void selection_translator_poll_decision()
    {
        using ST = goodybox::SelectionTranslator;
        // 超时最先判定：拍数达上限（25）不看其余输入；边界恰等 25 → 超时、24 → 不超时
        QCOMPARE(ST::decidePoll(25, false, false), ST::PollDecision::Timeout);
        QCOMPARE(ST::decidePoll(25, true, false), ST::PollDecision::Timeout);
        QCOMPARE(ST::decidePoll(30, true, true), ST::PollDecision::Timeout);
        QCOMPARE(ST::decidePoll(24, true, true), ST::PollDecision::Continue);
        QCOMPARE(ST::decidePoll(24, true, false), ST::PollDecision::Finish);
        QCOMPARE(ST::decidePoll(24, false, false), ST::PollDecision::Continue);

        // 序列号未变化：第 6 拍（≈600ms）重发 Ctrl+C、其余拍继续等
        //（重发分支 textEmpty 不参与决策，两值同验）
        QCOMPARE(ST::decidePoll(6, false, true), ST::PollDecision::Resend);
        QCOMPARE(ST::decidePoll(6, false, false), ST::PollDecision::Resend);
        QCOMPARE(ST::decidePoll(5, false, false), ST::PollDecision::Continue);
        QCOMPARE(ST::decidePoll(7, false, false), ST::PollDecision::Continue);

        // 序列号已变化：空文本（图片/清空）继续等、有文本完成
        QCOMPARE(ST::decidePoll(1, true, true), ST::PollDecision::Continue);
        QCOMPARE(ST::decidePoll(3, true, true), ST::PollDecision::Continue);
        QCOMPARE(ST::decidePoll(1, true, false), ST::PollDecision::Finish);
    }
    // ---- T4 网络错误→用户文案映射（UpdateDownloader::downloadFailureMessage） ----
    void update_download_failure_message()
    {
        using UD = goodybox::UpdateDownloader;
        // NoError：无失败文案（调用方按原 NoError 门卫不会进入失败分支）
        QVERIFY(UD::downloadFailureMessage(QNetworkReply::NoError, QString()).isEmpty());
        // 其余错误码统一「下载失败：<errorString>」透传
        QCOMPARE(UD::downloadFailureMessage(QNetworkReply::ConnectionRefusedError,
                                            QStringLiteral("Connection refused")),
                 QStringLiteral("下载失败：Connection refused"));
        QCOMPARE(UD::downloadFailureMessage(QNetworkReply::HostNotFoundError,
                                            QStringLiteral("Host not found")),
                 QStringLiteral("下载失败：Host not found"));
        QCOMPARE(UD::downloadFailureMessage(QNetworkReply::OperationCanceledError,
                                            QStringLiteral("operation canceled")),
                 QStringLiteral("下载失败：operation canceled"));
    }

    // ---- T4 残包判定（UpdateDownloader::isIncompleteInstaller：<5MB 拒装） ----
    void update_incomplete_installer_verdict()
    {
        using UD = goodybox::UpdateDownloader;
        // 残包拒装（临时文件整包删除、下次下载全量重来——本下载器无断点续传）
        QVERIFY(UD::isIncompleteInstaller(0));
        QVERIFY(UD::isIncompleteInstaller(5 * 1024 * 1024 - 1)); // 阈值差一字节：拒
        QVERIFY(!UD::isIncompleteInstaller(5 * 1024 * 1024)); // 恰达阈值：放行
        QVERIFY(!UD::isIncompleteInstaller(60 * 1024 * 1024)); // 正常安装包体量
    }

    // ---- T4 收尾分支先后（网络错误分支先行，残包分支其后；调用点同序） ----
    void update_download_finish_decision_order()
    {
        using goodybox::UpdateDownloader;
        // 分支一命中（网络错误）：文案已定，残包判定不参与收尾
        QVERIFY(!UpdateDownloader::downloadFailureMessage(
            QNetworkReply::TimeoutError, QStringLiteral("timeout")).isEmpty());
        // 无网络错误时才轮到分支二（残包）
        QVERIFY(UpdateDownloader::isIncompleteInstaller(1024));
        QVERIFY(!UpdateDownloader::isIncompleteInstaller(50 * 1024 * 1024));
    }
};

int runTranslationTests(int argc, char *argv[])
{
    TranslationTests test;
    return QTest::qExec(&test, argc, argv);
}

#include "domain_translation.moc"
