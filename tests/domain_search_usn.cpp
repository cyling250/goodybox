// ============================================================
// 域逻辑单元测试：全盘秒搜——查询解析 / 索引与匹配 / USN 记录解析
// （自 domain_tests.cpp @ e3a41d3 机械拆分：槽体与注释原文搬移，未改逻辑）
// ============================================================
#include "test_common.h"

#include "mcpserver/McpTools.h"
#include "core/search/FileIndex.h"       // T-093 全盘秒搜域逻辑
#include "core/search/SearchQuery.h"
#include "core/search/SearchEngine.h"    // 批 2：reconcileVolumes 纯函数直测
#include "core/search/UsnJournal.h"      // 批 1：usn_detail 解析纯函数直测

class SearchUsnTests : public QObject
{
    Q_OBJECT

private slots:
    // ---- T-093 全盘秒搜：查询解析 ----
    void search_query_parse()
    {
        // 空查询合法且为空
        SearchQuery q = parseSearchQuery(QString());
        QVERIFY(q.ok);
        QVERIFY(q.isEmpty());
        // 名词 + 三个过滤域各就各位
        q = parseSearchQuery(QStringLiteral("报告 path:文档 ext:docx;pdf size:>1mb"));
        QVERIFY(q.ok);
        QCOMPARE(q.nameTerms, QStringList{QStringLiteral("报告")});
        QCOMPARE(q.pathTerms, QStringList{QStringLiteral("文档")});
        QCOMPARE(q.exts.size(), 2);
        QCOMPARE(q.size.minBytes, 1024 * 1024LL + 1); // 严格大于
        QVERIFY(q.hasSizeFilter());
        // 大小写不敏感的前缀 + 逗号分组 + 点号剥离
        q = parseSearchQuery(QStringLiteral("EXT:.PNG,Jpg"));
        QVERIFY(q.ok);
        QVERIFY(q.nameTerms.isEmpty());
        QCOMPARE(q.exts.size(), 2);
        QVERIFY(q.exts.contains(QStringLiteral("png")));
        QVERIFY(q.exts.contains(QStringLiteral("jpg")));
        // 引号包空格（path:"program files"）
        q = parseSearchQuery(QStringLiteral("path:\"program files\""));
        QVERIFY(q.ok);
        QCOMPARE(q.pathTerms, QStringList{QStringLiteral("program files")});
        // 区间与单位变体
        q = parseSearchQuery(QStringLiteral("size:1mb..10mb"));
        QCOMPARE(q.size.minBytes, 1024 * 1024LL);
        QCOMPARE(q.size.maxBytes, 10 * 1024 * 1024LL);
        q = parseSearchQuery(QStringLiteral("size:<=2k"));
        QCOMPARE(q.size.maxBytes, 2048LL);
        QCOMPARE(q.size.minBytes, -1LL);
        // 语法错：ok=false + 中文原因
        q = parseSearchQuery(QStringLiteral("size:abc"));
        QVERIFY(!q.ok);
        QVERIFY(!q.error.isEmpty());
        // 通配符词标记不特殊——通配与否在匹配阶段判（含 * ? 才走通配）
        q = parseSearchQuery(QStringLiteral("*.jp?"));
        QVERIFY(q.ok);
        QCOMPARE(q.nameTerms.size(), 1);
    }

    // ---- T-093：索引增删/路径回溯/快照往返 ----
    void search_index_persistence_roundtrip()
    {
        FileIndex idx;
        // 根（frn5, parent 自身）+ 层级：5 → docs(100) → 报告.docx(101)/notes.txt(102)
        idx.upsert(5, 5, QStringLiteral("."), FileIndexEntry::kAttrDirectory);
        idx.upsert(100, 5, QStringLiteral("docs"), FileIndexEntry::kAttrDirectory);
        idx.upsert(101, 100, QStringLiteral("报告.docx"), 0, 0);
        idx.upsert(102, 100, QStringLiteral("notes.txt"), 0, 500);
        idx.upsert(103, 5, QStringLiteral("Pic.JPG"), 0, 2048);
        QCOMPARE(idx.count(), 5);

        // 路径回溯：中文/大小写原样，卷前缀拼接
        QCOMPARE(idx.pathFor(idx.indexOfFrn(101), QStringLiteral("Q:/")),
                 QStringLiteral("Q:/docs/报告.docx"));
        QCOMPARE(idx.pathFor(idx.indexOfFrn(103), QStringLiteral("Q:/")),
                 QStringLiteral("Q:/Pic.JPG"));

        // 折叠口径：查询用 foldLowerName，匹配走小写池
        QCOMPARE(foldLowerName(QStringLiteral("Pic.JPG")), QStringLiteral("pic.jpg"));

        // 覆盖插入（改名语义）：新名覆盖旧名，条目数不变
        idx.upsert(102, 100, QStringLiteral("notes2.txt"), 0, 500);
        QCOMPARE(idx.count(), 5);
        QCOMPARE(idx.pathFor(idx.indexOfFrn(102), QStringLiteral("Q:/")),
                 QStringLiteral("Q:/docs/notes2.txt"));
        // 摘除：swap-with-last 不留悬垂
        idx.removeByFrn(102);
        QCOMPARE(idx.count(), 4);
        QCOMPARE(idx.indexOfFrn(102), -1);

        // 快照往返：卷签名 + 条目数 + 路径重建逐项一致
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString snap = dir.path() + QStringLiteral("/Q.idx");
        QString err;
        QVERIFY(idx.save(snap, QChar('Q'), 12345, 777, 999, &err));
        FileIndex loaded;
        QChar dl;
        quint64 serial = 0, jid = 0, us = 0;
        QVERIFY(loaded.load(snap, &dl, &serial, &jid, &us));
        QCOMPARE(dl, QChar('Q'));
        QCOMPARE(serial, quint64(12345));
        QCOMPARE(jid, quint64(777));
        QCOMPARE(us, quint64(999));
        QCOMPARE(loaded.count(), idx.count());
        QCOMPARE(loaded.pathFor(loaded.indexOfFrn(101), QStringLiteral("Q:/")),
                 QStringLiteral("Q:/docs/报告.docx"));
        // 校验失败路径：坏 magic / 尾部截断
        QFile bad(snap + QStringLiteral(".bad"));
        QVERIFY(bad.open(QIODevice::WriteOnly));
        bad.write("XXXXXXXX", 8);
        bad.close();
        FileIndex badIdx;
        QVERIFY(!badIdx.load(snap + QStringLiteral(".bad"), &dl, &serial, &jid, &us));
        QFile trunc(snap + QStringLiteral(".trunc"));
        QVERIFY(trunc.open(QIODevice::WriteOnly));
        QFile src(snap);
        QVERIFY(src.open(QIODevice::ReadOnly));
        trunc.write(src.readAll().left(64)); // 只留头，条目缺失
        src.close();
        trunc.close();
        QVERIFY(!badIdx.load(snap + QStringLiteral(".trunc"), &dl, &serial, &jid, &us));
    }

    // ---- T-093：纯查询执行（子串/通配/ext/path/size 双来源） ----
    void search_file_index_matching()
    {
        FileIndex idx;
        idx.upsert(5, 5, QStringLiteral("."), FileIndexEntry::kAttrDirectory);
        idx.upsert(100, 5, QStringLiteral("docs"), FileIndexEntry::kAttrDirectory);
        idx.upsert(101, 100, QStringLiteral("报告.docx"), 0, 0); // 尺寸未知 → 懒 stat
        idx.upsert(102, 100, QStringLiteral("notes.txt"), 0, 500);
        idx.upsert(103, 5, QStringLiteral("Pic.JPG"), 0, 2048);

        // 名词子串（大小写不敏感）
        SearchOutcome o = searchFileIndex(idx, QStringLiteral("Q:/"),
                                          parseSearchQuery(QStringLiteral("报告")), 50, 100);
        QCOMPARE(o.totalMatches, 1);
        QCOMPARE(o.results.at(0).path, QStringLiteral("Q:/docs/报告.docx"));
        QCOMPARE(o.results.at(0).name, QStringLiteral("报告.docx"));
        // 英文大小写
        o = searchFileIndex(idx, QStringLiteral("Q:/"), parseSearchQuery(QStringLiteral("PIC")), 50, 100);
        QCOMPARE(o.totalMatches, 1);
        // 通配符
        o = searchFileIndex(idx, QStringLiteral("Q:/"), parseSearchQuery(QStringLiteral("*.jp?")), 50, 100);
        QCOMPARE(o.totalMatches, 1);
        // ext 过滤（含点与大小写变体已在 parse 层归一）
        o = searchFileIndex(idx, QStringLiteral("Q:/"), parseSearchQuery(QStringLiteral("ext:jpg")), 50, 100);
        QCOMPARE(o.totalMatches, 1);
        QCOMPARE(o.results.at(0).name, QStringLiteral("Pic.JPG"));
        // path + 名词 AND
        o = searchFileIndex(idx, QStringLiteral("Q:/"),
                            parseSearchQuery(QStringLiteral("path:docs txt")), 50, 100);
        QCOMPARE(o.totalMatches, 1);
        QCOMPARE(o.results.at(0).name, QStringLiteral("notes.txt"));
        // size 过滤：自带尺寸直判（2048 > 1kb 入，500 不入）；未知尺寸 stat
        // 兜底但盘上无此文件 → 0 不入。totalMatches 为 size 过滤前口径
        //（SearchQuery.h 注释：避免对全量未知尺寸条目 stat），results 为过滤后
        o = searchFileIndex(idx, QStringLiteral("Q:/"), parseSearchQuery(QStringLiteral("size:>1kb")), 50, 100);
        QCOMPARE(o.totalMatches, 5);
        QCOMPARE(o.results.size(), 1);
        QCOMPARE(o.results.at(0).name, QStringLiteral("Pic.JPG"));
        // 多词 AND：都不沾 → 0 命中
        o = searchFileIndex(idx, QStringLiteral("Q:/"),
                            parseSearchQuery(QStringLiteral("foo bar")), 50, 100);
        QCOMPARE(o.totalMatches, 0);
        QVERIFY(o.results.isEmpty());
        // limit 截断：totalMatches 仍为全量命中数
        o = searchFileIndex(idx, QStringLiteral("Q:/"), parseSearchQuery(QStringLiteral("o")), 1, 100);
        QCOMPARE(o.totalMatches, 3); // docs/notes.txt/Pic.JPG 名内含 'o'
        QCOMPARE(o.results.size(), 1);
    }

    // ---- T-093：MCP search_files 工具（校验 + 空快照 + 伪造快照） ----
    void mcp_search_files_tool()
    {
        QTemporaryDir dataDir;
        QVERIFY(dataDir.isValid());
        McpToolResult r;
        // 入参校验：缺 query / query 全是过滤域外的空词 / size 语法错
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_search_files"), QJsonObject{}, &r));
        QVERIFY(r.isError);
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_search_files"),
                QJsonObject{{"query", QStringLiteral("size:abc")}}, &r));
        QVERIFY(r.isError);
        // 无快照：明确报错（提示先开主程序建索引），不静默空成功
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_search_files"),
                QJsonObject{{"query", QStringLiteral("hello")}}, &r));
        QVERIFY(r.isError);
        QVERIFY(r.payload.value(QStringLiteral("error")).toString()
                    .contains(QStringLiteral("索引")));
        // 伪造『不存在卷 @』的快照：卷不可访问走 stale 返回 + notes 提示
        const QString idxDir = dataDir.path() + QStringLiteral("/search-index");
        QVERIFY(QDir().mkpath(idxDir));
        FileIndex idx;
        idx.upsert(5, 5, QStringLiteral("."), FileIndexEntry::kAttrDirectory);
        idx.upsert(50, 5, QStringLiteral("hello.txt"), 0, 12);
        QVERIFY(idx.save(idxDir + QStringLiteral("/@.idx"), QChar('@'), 1, 2, 3));
        QVERIFY(goodybox::runDomainTool(QString(), dataDir.path(),
                QStringLiteral("goodybox_search_files"),
                QJsonObject{{"query", QStringLiteral("hello")}}, &r));
        QVERIFY(!r.isError);
        QCOMPARE(r.payload.value(QStringLiteral("returned")).toDouble(), 1.0);
        QCOMPARE(r.payload.value(QStringLiteral("results")).toArray()
                     .at(0).toObject().value(QStringLiteral("path")).toString(),
                 QStringLiteral("@:/hello.txt"));
        QVERIFY(!r.payload.value(QStringLiteral("notes")).toArray().isEmpty());
    }
    // ============================================================
    // /optimize 批 1：测试保护网（USN 解析纯函数 / 查询与路径口径 /
    // 热键矩阵 / 托管任务升级 / 调度顺序 / 主题 token 完整性）
    // ============================================================

    // 守护 parseRecord 双布局解析：V4 形与经典 V2 的字段抽取、FRN 低 48 位
    // 掩码、end 紧贴缓冲尾边界，以及全部拒绝分支
    void usn_parse_record_layouts()
    {
        auto putU16 = [](quint8 *p, quint16 v) { memcpy(p, &v, sizeof(v)); };
        auto putU32 = [](quint8 *p, quint32 v) { memcpy(p, &v, sizeof(v)); };
        auto putU64 = [](quint8 *p, quint64 v) { memcpy(p, &v, sizeof(v)); };

        // V4 形（FileNameOffset@58 == 60）：rl=80，名字恰好顶到缓冲尾
        std::vector<quint8> v4(80, 0);
        putU32(v4.data(), 80);                        // RecordLength@0
        putU64(v4.data() + 8, 0xABC1000000000065ULL); // FRN@8（高 16 位序号非零）
        putU64(v4.data() + 16, 0x0005000000000005ULL); // parent@16（低 48 位=5）
        putU32(v4.data() + 40, 0x00000100);           // reason@40（FileCreate）
        putU32(v4.data() + 52, 0x20);                 // attrs@52
        putU16(v4.data() + 56, 20);                   // nameLen@56（字节数）
        putU16(v4.data() + 58, 60);                   // FileNameOffset@58 == 60 → V4
        memcpy(v4.data() + 60, L"report.txt", 20);    // name@60
        usn_detail::ParsedRecord r;
        // end 恰好等于 p+rl：紧贴缓冲尾的正常记录
        QVERIFY(usn_detail::parseRecord(v4.data(), v4.data() + v4.size(), r));
        QCOMPARE(r.frn, quint64(0x65)); // 低 48 位掩码后 = 101
        QCOMPARE(r.parent, quint64(5));
        QCOMPARE(r.reason, quint32(0x00000100));
        QCOMPARE(r.attrs, quint32(0x20));
        QCOMPARE(r.nameLen, 10);
        QCOMPARE(QString::fromWCharArray(r.name, r.nameLen),
                 QStringLiteral("report.txt"));

        // 经典 V2（FRN@12/parent@20/reason@44/attrs@56/nameLen@60/nameOff@62）
        std::vector<quint8> v2(74, 0);
        putU32(v2.data(), 74);
        putU64(v2.data() + 12, 0x7FFF0000000000C8ULL); // FRN@12（低 48 位=200）
        putU64(v2.data() + 20, 0x0001000000000064ULL); // parent@20（低 48 位=100）
        putU32(v2.data() + 44, 0x00002000);            // reason@44（RenameNewName）
        putU32(v2.data() + 56, 0x10);                  // attrs@56（目录）
        putU16(v2.data() + 60, 10);                    // nameLen@60（字节数）
        putU16(v2.data() + 62, 64);                    // nameOff@62
        memcpy(v2.data() + 64, L"notes", 10);          // name@nameOff
        QVERIFY(usn_detail::parseRecord(v2.data(), v2.data() + v2.size(), r));
        QCOMPARE(r.frn, quint64(0xC8));
        QCOMPARE(r.parent, quint64(0x64));
        QCOMPARE(r.reason, quint32(0x00002000));
        QCOMPARE(r.attrs, quint32(0x10));
        QCOMPARE(r.nameLen, 5);
        QCOMPARE(QString::fromWCharArray(r.name, r.nameLen), QStringLiteral("notes"));

        // 拒绝：缓冲不足 60 字节
        QVERIFY(!usn_detail::parseRecord(v4.data(), v4.data() + 59, r));
        // 拒绝：rl < 60
        putU32(v4.data(), 59);
        QVERIFY(!usn_detail::parseRecord(v4.data(), v4.data() + v4.size(), r));
        // 拒绝：p + rl 越过 end
        putU32(v4.data(), 200);
        QVERIFY(!usn_detail::parseRecord(v4.data(), v4.data() + v4.size(), r));
        putU32(v4.data(), 80); // 恢复
        // 拒绝：nameLen == 0
        putU16(v4.data() + 56, 0);
        QVERIFY(!usn_detail::parseRecord(v4.data(), v4.data() + v4.size(), r));
        // 拒绝：名字越出记录长度（60 + 24 > 80）
        putU16(v4.data() + 56, 24);
        QVERIFY(!usn_detail::parseRecord(v4.data(), v4.data() + v4.size(), r));
    }

    // 守护 applyUsaFixups：USA 校验值换回真实数据的原地修复与全部拒绝分支
    void usn_apply_usa_fixups()
    {
        auto putU16 = [](quint8 *p, quint16 v) { memcpy(p, &v, sizeof(v)); };
        auto tailU16 = [](std::vector<quint8> &rec, quint32 off) {
            quint16 v = 0;
            memcpy(&v, rec.data() + off, 2);
            return v;
        };
        // 1024 字节 = 2 扇区：usaOffset=0x30、usaCount=3、USA=[3,0xAAAA,0xBBBB]，
        // 两扇区尾（偏移 510/1022）预置 USA[0]=3
        auto makeRec = [&putU16](quint16 tail0, quint16 tail1) {
            std::vector<quint8> rec(1024, 0);
            memcpy(rec.data(), "FILE", 4);      // 签名 'FILE'
            putU16(rec.data() + 4, 0x30);       // usaOffset@4
            putU16(rec.data() + 6, 3);          // usaCount@6
            putU16(rec.data() + 0x30, 3);       // USA[0] 校验值
            putU16(rec.data() + 0x32, 0xAAAA);  // USA[1] → 扇区 1 真值
            putU16(rec.data() + 0x34, 0xBBBB);  // USA[2] → 扇区 2 真值
            putU16(rec.data() + 510, tail0);
            putU16(rec.data() + 1022, tail1);
            return rec;
        };

        auto rec = makeRec(3, 3);
        QVERIFY(usn_detail::applyUsaFixups(rec.data(), quint32(rec.size())));
        QCOMPARE(tailU16(rec, 510), quint16(0xAAAA)); // 扇区尾换回真实数据
        QCOMPARE(tailU16(rec, 1022), quint16(0xBBBB));

        // 拒绝：签名错
        auto bad = makeRec(3, 3);
        memcpy(bad.data(), "FILO", 4);
        QVERIFY(!usn_detail::applyUsaFixups(bad.data(), quint32(bad.size())));
        // 拒绝：usaOffset < 48
        bad = makeRec(3, 3);
        putU16(bad.data() + 4, 32);
        QVERIFY(!usn_detail::applyUsaFixups(bad.data(), quint32(bad.size())));
        // 拒绝：usaCount 与 recLen/512 不符（1024 字节需 3）
        bad = makeRec(3, 3);
        putU16(bad.data() + 6, 2);
        QVERIFY(!usn_detail::applyUsaFixups(bad.data(), quint32(bad.size())));
        // 拒绝：扇区尾陈旧（≠USA[0]）
        bad = makeRec(4, 3);
        QVERIFY(!usn_detail::applyUsaFixups(bad.data(), quint32(bad.size())));
    }

    // 守护 parseDataRuns：多 run 解析（长度字段 1–2 字节、负偏移单字节
    // 0xFF 符号扩展为 -1 使 LCN 递减）与全部拒绝分支
    void usn_parse_data_runs()
    {
        auto putU16 = [](quint8 *p, quint16 v) { memcpy(p, &v, sizeof(v)); };
        // 属性缓冲 64 字节：偏移 0x20 处放 u16 runlist 偏移，其后跟 runlist
        //（runlist 起点取 0x24，避开 0x20-0x21 的偏移字段本身）
        auto makeAttr = [&putU16](quint16 runListOffset) {
            std::vector<quint8> attr(64, 0);
            putU16(attr.data() + 0x20, runListOffset);
            return attr;
        };

        // 两个 run：[1,1]=+5 簇@LCN2；[2,1]=256 簇、偏移单字节 0xFF → 符号
        // 扩展为 -1 → LCN 递减到 1
        auto attr = makeAttr(0x24);
        attr[0x24] = 0x11;          // 头字节：lenBytes=1, offBytes=1
        attr[0x25] = 5;             // clusters
        attr[0x26] = 2;             // delta +2
        attr[0x27] = 0x12;          // 头字节：lenBytes=2, offBytes=1
        attr[0x28] = 0x00;
        attr[0x29] = 0x01;          // clusters = 0x0100 = 256
        attr[0x2A] = quint8(0xFF);  // delta = -1（符号扩展）
        std::vector<usn_detail::DataRun> runs;
        QVERIFY(usn_detail::parseDataRuns(attr.data(), quint32(attr.size()), runs));
        QCOMPARE(runs.size(), qsizetype(2));
        QCOMPARE(runs[0].lcn, quint64(2));
        QCOMPARE(runs[0].clusters, quint64(5));
        QCOMPARE(runs[1].lcn, quint64(1)); // 2 + (-1)：负偏移递减
        QCOMPARE(runs[1].clusters, quint64(256));

        // 拒绝：runlist 偏移为 0
        attr = makeAttr(0);
        runs.clear();
        QVERIFY(!usn_detail::parseDataRuns(attr.data(), quint32(attr.size()), runs));
        // 拒绝：偏移 ≥ attrLen
        attr = makeAttr(64);
        runs.clear();
        QVERIFY(!usn_detail::parseDataRuns(attr.data(), quint32(attr.size()), runs));
        // 拒绝：lenBytes == 0（头字节 0x10）
        attr = makeAttr(0x24);
        attr[0x24] = 0x10;
        runs.clear();
        QVERIFY(!usn_detail::parseDataRuns(attr.data(), quint32(attr.size()), runs));
        // 拒绝：lenBytes > 8（头字节 0x09）
        attr = makeAttr(0x24);
        attr[0x24] = 0x09;
        runs.clear();
        QVERIFY(!usn_detail::parseDataRuns(attr.data(), quint32(attr.size()), runs));
        // 拒绝：runlist 截断（p + lenBytes + offBytes > attr 末尾）
        attr = makeAttr(62);
        attr[62] = 0x24; // lenBytes=4, offBytes=2，但只剩 1 字节
        runs.clear();
        QVERIFY(!usn_detail::parseDataRuns(attr.data(), quint32(attr.size()), runs));
        // 拒绝：空 runlist（首字节 0 = 终止符）
        attr = makeAttr(0x24);
        attr[0x24] = 0;
        runs.clear();
        QVERIFY(!usn_detail::parseDataRuns(attr.data(), quint32(attr.size()), runs));
    }

    // 守护 harvestRecordNames：$FILE_NAME 提取（parent 低 48 位/isDir 按
    // flagsFn & 0x10000000/realSize/名字）、DOS 8.3 别名跳过与拒绝分支
    void usn_harvest_record_names()
    {
        auto putU16 = [](quint8 *p, quint16 v) { memcpy(p, &v, sizeof(v)); };
        auto putU32 = [](quint8 *p, quint32 v) { memcpy(p, &v, sizeof(v)); };
        auto putU64 = [](quint8 *p, quint64 v) { memcpy(p, &v, sizeof(v)); };
        // 常驻 $FILE_NAME 属性（type 0x30、无属性名）：返回 8 对齐属性长度
        auto putFileNameAttr = [&](std::vector<quint8> &rec, quint32 off,
                                   quint64 parentRaw, quint32 flagsFn,
                                   quint64 realSize, const wchar_t *name,
                                   quint8 nsId) {
            const quint32 nameChars = quint32(wcslen(name));
            const quint32 valueOff = 0x18; // 常驻属性头 24 字节后即值
            const quint32 valueLen = 66 + nameChars * 2; // 结构 66 字节 + 名字
            const quint32 attrLen = (valueOff + valueLen + 7) & ~7u;
            putU32(rec.data() + off, 0x30);            // type = $FILE_NAME
            putU32(rec.data() + off + 4, attrLen);     // length
            rec[off + 8] = 0;                          // nonResident = 常驻
            rec[off + 9] = 0;                          // nameLength = 无属性名
            putU32(rec.data() + off + 0x10, valueLen); // valueLength
            putU16(rec.data() + off + 0x14, quint16(valueOff)); // valueOffset
            quint8 *fn = rec.data() + off + valueOff;
            putU64(fn, parentRaw);      // parentFrn
            putU64(fn + 48, realSize);  // realSize（times/allocatedSize 留 0）
            putU32(fn + 56, flagsFn);   // flagsFn：0x10000000 = 目录
            fn[64] = quint8(nameChars); // nameLength（字符数）
            fn[65] = nsId;              // namespaceId：2 = DOS 8.3
            for (quint32 i = 0; i < nameChars; ++i) // WCHAR 名字紧随结构
                putU16(fn + 66 + i * 2, quint16(name[i]));
            return attrLen;
        };
        auto makeRec = [&](quint16 flags) {
            std::vector<quint8> rec(176, 0);
            memcpy(rec.data(), "FILE", 4);
            putU16(rec.data() + 20, 32);    // firstAttributeOffset@20
            putU16(rec.data() + 22, flags); // flags@22：bit0 = in use
            const quint32 len = putFileNameAttr(rec, 32, 0x0007000000000064ULL,
                                                0x20, 1234, L"report.txt", 1);
            putU32(rec.data() + 32 + len, 0xFFFFFFFFu); // 属性终止符
            return rec;
        };

        // 正常记录：首个非 DOS 名被取出；parent 掩码/isDir/realSize 齐全
        auto rec = makeRec(1);
        usn_detail::Harvested hv;
        QVERIFY(usn_detail::harvestRecordNames(rec.data(), quint32(rec.size()), hv));
        QCOMPARE(hv.parent, quint64(0x64)); // 0x0007_0000_0000_0064 → 100
        QVERIFY(!hv.isDir);
        QCOMPARE(hv.realSize, quint64(1234));
        QCOMPARE(hv.nameLen, 10);
        QCOMPARE(QString::fromWCharArray(hv.name, hv.nameLen),
                 QStringLiteral("report.txt"));

        // DOS 8.3 别名（namespaceId==2）被跳过，取其后的 Win32 名
        {
            std::vector<quint8> dos(304, 0);
            memcpy(dos.data(), "FILE", 4);
            putU16(dos.data() + 20, 32);
            putU16(dos.data() + 22, 1);
            const quint32 len0 = putFileNameAttr(dos, 32, 5, 0x20, 0,
                                                 L"REPORT~1.TXT", 2);
            const quint32 len1 = putFileNameAttr(dos, 32 + len0, 5, 0x10000000,
                                                 0, L"Report.txt", 1);
            putU32(dos.data() + 32 + len0 + len1, 0xFFFFFFFFu);
            QVERIFY(usn_detail::harvestRecordNames(dos.data(), quint32(dos.size()), hv));
            QCOMPARE(QString::fromWCharArray(hv.name, hv.nameLen),
                     QStringLiteral("Report.txt"));
            QCOMPARE(hv.nameLen, 10);
            QCOMPARE(hv.parent, quint64(5));
            QVERIFY(hv.isDir); // flagsFn & 0x10000000 → 目录
        }

        // 拒绝：未使用记录（flags bit0 == 0，空闲/已删槽位）
        rec = makeRec(0);
        QVERIFY(!usn_detail::harvestRecordNames(rec.data(), quint32(rec.size()), hv));
        // 拒绝：无 $FILE_NAME，首个属性即终止符
        {
            std::vector<quint8> none(64, 0);
            memcpy(none.data(), "FILE", 4);
            putU16(none.data() + 20, 32);
            putU16(none.data() + 22, 1);
            putU32(none.data() + 32, 0xFFFFFFFFu);
            QVERIFY(!usn_detail::harvestRecordNames(none.data(), quint32(none.size()), hv));
        }
        // 拒绝：名字越出属性末尾（nameLength 虚大 → 名字边界检查失败）
        {
            std::vector<quint8> big(176, 0);
            memcpy(big.data(), "FILE", 4);
            putU16(big.data() + 20, 32);
            putU16(big.data() + 22, 1);
            putFileNameAttr(big, 32, 5, 0x20, 0, L"x", 1);
            big[32 + 0x18 + 64] = 200; // nameLength 字段（值头 +0x40）虚写 200 字符
            QVERIFY(!usn_detail::harvestRecordNames(big.data(), quint32(big.size()), hv));
        }
    }

    // 守护 wildcardMatch 经典通配符语义：精确串、* 吞多段带回溯、? 恰一
    // 字符、结尾连续 *；两侧须已折叠小写（口径见 SearchQuery.h）
    void search_wildcard_match()
    {
        // 精确串
        QVERIFY(wildcardMatch(u"report.txt", u"report.txt"));
        // * 吞多段（含跨点段）
        QVERIFY(wildcardMatch(u"notes.txt", u"*.txt"));
        QVERIFY(wildcardMatch(u"a.tar.bz2", u"a*bz2"));
        // ? 恰一字符：多了少了都不行
        QVERIFY(wildcardMatch(u"abc", u"a?c"));
        QVERIFY(!wildcardMatch(u"ac", u"a?c"));
        QVERIFY(!wildcardMatch(u"abbc", u"a?c"));
        // a*bc 回溯：失败后回退 * 重新吞段
        QVERIFY(wildcardMatch(u"abcbc", u"a*bc"));
        QVERIFY(!wildcardMatch(u"abcc", u"a*bc"));
        // 结尾连续 *（含匹配空尾）
        QVERIFY(wildcardMatch(u"abcdef", u"abc**"));
        QVERIFY(wildcardMatch(u"abc", u"abc*"));
        // 不匹配返回 false
        QVERIFY(!wildcardMatch(u"notes.txt", u"*.doc"));
        QVERIFY(!wildcardMatch(u"foo", u"bar"));
    }

    // 守护 FileIndex::pathFor 断链/循环父链的韧性：断点 "(?)" 占位不中断、
    // 循环链由深度护栏（128 层）终止且不丢失名字
    void file_index_path_for_broken_chain()
    {
        FileIndex idx;
        idx.upsert(5, 5, QStringLiteral("."), FileIndexEntry::kAttrDirectory);
        idx.upsert(300, 999, QStringLiteral("orphan.txt"), 0); // 父 999 不存在
        idx.upsert(301, 300, QStringLiteral("child.txt"), 0);  // 挂在断链条目下
        idx.upsert(200, 201, QStringLiteral("cycleA"), FileIndexEntry::kAttrDirectory);
        idx.upsert(201, 200, QStringLiteral("cycleB"), FileIndexEntry::kAttrDirectory); // A→B→A

        // 断链："(?)" 占位出现在断点，条目自身路径仍可返回
        QCOMPARE(idx.pathFor(idx.indexOfFrn(300), QStringLiteral("Q:/")),
                 QStringLiteral("Q:/(?)/orphan.txt"));
        // 断链之下：占位之上仍能拼到断链条目自身名（实现口径：父链收集先于
        // 父项检查，断链条目名字保留在占位之后）
        QCOMPARE(idx.pathFor(idx.indexOfFrn(301), QStringLiteral("Q:/")),
                 QStringLiteral("Q:/(?)/orphan.txt/child.txt"));

        // 循环父链：护栏兜底终止；占位 + 两个名字各出现 64 次（128 层）
        const QString cyc = idx.pathFor(idx.indexOfFrn(200), QStringLiteral("Q:/"));
        QVERIFY(cyc.contains(QStringLiteral("(?)")));
        QCOMPARE(cyc.count(QStringLiteral("cycleA")), qsizetype(64));
        QCOMPARE(cyc.count(QStringLiteral("cycleB")), qsizetype(64));
    }

    // 守护 parseSearchQuery size: 边界口径（运算符/单位/区间互换/引号带
    // 空格/过滤叠加/错误文案）；期望值全部按 SearchQuery.cpp 实现推导
    void search_query_size_edges()
    {
        SearchQuery q = parseSearchQuery(QStringLiteral("size:=5kb"));
        QVERIFY(q.ok);
        QCOMPARE(q.size.minBytes, 5120LL);
        QCOMPARE(q.size.maxBytes, 5120LL); // = 为精确匹配（min=max）
        // 无运算符 = 同精确匹配
        q = parseSearchQuery(QStringLiteral("size:5kb"));
        QVERIFY(q.ok);
        QCOMPARE(q.size.minBytes, 5120LL);
        QCOMPARE(q.size.maxBytes, 5120LL);
        // 单位带空格须引号包住（词法按空格切 token）
        q = parseSearchQuery(QStringLiteral("size:\"5 KB\""));
        QVERIFY(q.ok);
        QCOMPARE(q.size.minBytes, 5120LL);
        QCOMPARE(q.size.maxBytes, 5120LL);
        QVERIFY(q.nameTerms.isEmpty());
        // 不带引号的 "5 KB"：size:5（5 字节）+ "kb" 落成名词——token 口径如此
        q = parseSearchQuery(QStringLiteral("size:5 kb"));
        QVERIFY(q.ok);
        QCOMPARE(q.size.minBytes, 5LL);
        QCOMPARE(q.size.maxBytes, 5LL);
        QCOMPARE(q.nameTerms, QStringList{QStringLiteral("kb")});
        // 区间与上下界互换自动纠正
        q = parseSearchQuery(QStringLiteral("size:1mb..10mb"));
        QVERIFY(q.ok);
        QCOMPARE(q.size.minBytes, 1024 * 1024LL);
        QCOMPARE(q.size.maxBytes, 10 * 1024 * 1024LL);
        q = parseSearchQuery(QStringLiteral("size:10mb..1mb"));
        QVERIFY(q.ok);
        QCOMPARE(q.size.minBytes, 1024 * 1024LL);
        QCOMPARE(q.size.maxBytes, 10 * 1024 * 1024LL);
        // 各运算符
        q = parseSearchQuery(QStringLiteral("size:>=1k"));
        QVERIFY(q.ok);
        QCOMPARE(q.size.minBytes, 1024LL);
        QCOMPARE(q.size.maxBytes, -1LL);
        q = parseSearchQuery(QStringLiteral("size:<100"));
        QVERIFY(q.ok);
        QCOMPARE(q.size.maxBytes, 99LL); // 严格小于
        QCOMPARE(q.size.minBytes, -1LL);
        q = parseSearchQuery(QStringLiteral("size:<=2k"));
        QVERIFY(q.ok);
        QCOMPARE(q.size.maxBytes, 2048LL);
        QCOMPARE(q.size.minBytes, -1LL);
        // 名词 AND + 过滤域叠加
        q = parseSearchQuery(QStringLiteral("report size:>10mb"));
        QVERIFY(q.ok);
        QCOMPARE(q.nameTerms, QStringList{QStringLiteral("report")});
        QCOMPARE(q.size.minBytes, 10 * 1024 * 1024LL + 1); // 严格大于
        QCOMPARE(q.size.maxBytes, -1LL);
        q = parseSearchQuery(QStringLiteral("path:docs ext:pdf size:>=1mb"));
        QVERIFY(q.ok);
        QCOMPARE(q.pathTerms, QStringList{QStringLiteral("docs")});
        QCOMPARE(q.exts, QStringList{QStringLiteral("pdf")});
        QCOMPARE(q.size.minBytes, 1024 * 1024LL);

        // 错误文案：空值 / 未知单位 / 运算符后无数字
        q = parseSearchQuery(QStringLiteral("size:"));
        QVERIFY(!q.ok);
        QVERIFY(q.error.contains(QStringLiteral("缺少")));
        q = parseSearchQuery(QStringLiteral("size:5xy"));
        QVERIFY(!q.ok);
        QVERIFY(q.error.contains(QStringLiteral("不认识")));
        q = parseSearchQuery(QStringLiteral("size:>"));
        QVERIFY(!q.ok);
        QVERIFY(q.error.contains(QStringLiteral("不认识")));
        // 三连点 `1mb...10mb`（多打一个点）：S6 收紧后按多点写法报错，不再
        // 宽容切分成 "1mb" + ".10mb" 那种 [0.1mb, 1mb] 错位区间
        q = parseSearchQuery(QStringLiteral("size:1mb...10mb"));
        QVERIFY(!q.ok);
        QVERIFY(q.error.contains(QStringLiteral("区间")));
    }
    // ============================================================
    // /optimize 批 2：搜索引擎修复的保护用例（盘位对账 / V2 越界守卫 /
    // size 溢出与多点区间）
    // ============================================================

    // 守护盘位对账纯函数：在线卷保留索引与就绪态、noUsn 清旗借重扫重试、
    // 序列号刷新、消失卷丢弃、新卷空白追加、结果顺序随 found（不触盘不触 Win32）
    void search_engine_reconcile_volumes()
    {
        std::vector<search_detail::VolumeState> volumes;
        auto seed = [&volumes](QChar drive, bool ready, bool noUsn, quint64 serial) {
            search_detail::VolumeState v;
            v.drive = drive;
            v.rootPrefix = drive + QStringLiteral(":/");
            v.serial = serial;
            v.ready = ready;
            v.noUsn = noUsn;
            volumes.push_back(std::move(v));
        };

        // (a) 旧表 [C 就绪, D 不可索引]，found 同序：D 清旗重试、序列号刷新
        seed(QLatin1Char('C'), true, false, 1);
        seed(QLatin1Char('D'), false, true, 2);
        SearchEngine::reconcileVolumes(volumes,
                                       {{QLatin1Char('C'), 1}, {QLatin1Char('D'), 2}});
        QCOMPARE(volumes.size(), size_t(2));
        QVERIFY(volumes[0].ready);
        QVERIFY(!volumes[0].noUsn);
        QVERIFY(!volumes[1].noUsn); // 上一轮判不可索引的卷借重扫重试
        QCOMPARE(volumes[1].serial, quint64(2));

        // (b) found 里没有 D：消失的卷被丢弃
        SearchEngine::reconcileVolumes(volumes, {{QLatin1Char('C'), 1}});
        QCOMPARE(volumes.size(), size_t(1));
        QCOMPARE(volumes[0].drive, QChar(QLatin1Char('C')));

        // (c) 新卷以空白状态追加在末尾
        SearchEngine::reconcileVolumes(volumes,
                                       {{QLatin1Char('C'), 1}, {QLatin1Char('E'), 3}});
        QCOMPARE(volumes.size(), size_t(2));
        QCOMPARE(volumes[1].drive, QChar(QLatin1Char('E')));
        QCOMPARE(volumes[1].rootPrefix, QStringLiteral("E:/"));
        QVERIFY(!volumes[1].ready);
        QVERIFY(!volumes[1].noUsn);
        QCOMPARE(volumes[1].serial, quint64(3));

        // (d) 已就绪卷序列号变化（重格式化）：就绪态保持，序列号刷新——快照
        // 自然失配重建
        SearchEngine::reconcileVolumes(volumes,
                                       {{QLatin1Char('C'), 99}, {QLatin1Char('E'), 3}});
        QCOMPARE(volumes.size(), size_t(2));
        QVERIFY(volumes[0].ready);
        QCOMPARE(volumes[0].serial, quint64(99));

        // (e) 结果顺序随 found：与旧表相反也照排，就绪态跟随卷本身
        SearchEngine::reconcileVolumes(volumes,
                                       {{QLatin1Char('E'), 3}, {QLatin1Char('C'), 99}});
        QCOMPARE(volumes.size(), size_t(2));
        QCOMPARE(volumes[0].drive, QChar(QLatin1Char('E')));
        QCOMPARE(volumes[1].drive, QChar(QLatin1Char('C')));
        QVERIFY(volumes[1].ready);
    }

    // 守护经典 V2 分支的越界读守卫（S4）：记录长度不足 64 字节（nameLen/nameOff
    // 在 @60/@62）时拒绝而非读到缓冲尾之外；合法 V2 紧贴缓冲尾仍解析成功
    void usn_parse_record_truncated_v2_tail()
    {
        auto putU16 = [](quint8 *p, quint16 v) { memcpy(p, &v, sizeof(v)); };
        auto putU32 = [](quint8 *p, quint32 v) { memcpy(p, &v, sizeof(v)); };
        auto putU64 = [](quint8 *p, quint64 v) { memcpy(p, &v, sizeof(v)); };
        usn_detail::ParsedRecord r;

        // rl == 60、缓冲恰 60 字节：旧实现会在 @60/@62 越界读缓冲尾
        std::vector<quint8> r60(60, 0);
        putU32(r60.data(), 60);     // RecordLength@0
        putU16(r60.data() + 58, 0); // FileNameOffset@58 != 60 → 走经典 V2 分支
        QVERIFY(!usn_detail::parseRecord(r60.data(), r60.data() + r60.size(), r));

        // rl == 62、缓冲恰 62 字节：同样不足 64
        std::vector<quint8> r62(62, 0);
        putU32(r62.data(), 62);
        putU16(r62.data() + 58, 0);
        QVERIFY(!usn_detail::parseRecord(r62.data(), r62.data() + r62.size(), r));

        // 合法 V2（rl = 64 + 2×名字字符数 = 70，名字 "abc"）紧贴缓冲尾
        std::vector<quint8> ok(70, 0);
        putU32(ok.data(), 70);
        putU64(ok.data() + 12, 0x1234);     // FRN@12
        putU64(ok.data() + 20, 0x5678);     // parent@20
        putU32(ok.data() + 44, 0x00000100); // reason@44（FileCreate）
        putU32(ok.data() + 56, 0x20);       // attrs@56
        putU16(ok.data() + 60, 6);          // nameLen@60（字节数）
        putU16(ok.data() + 62, 64);         // nameOff@62
        memcpy(ok.data() + 64, L"abc", 6);  // name@64
        QVERIFY(usn_detail::parseRecord(ok.data(), ok.data() + ok.size(), r));
        QCOMPARE(r.frn, quint64(0x1234));
        QCOMPARE(r.parent, quint64(0x5678));
        QCOMPARE(r.reason, quint32(0x00000100));
        QCOMPARE(r.attrs, quint32(0x20));
        QCOMPARE(r.nameLen, 3);
        QCOMPARE(QString::fromWCharArray(r.name, r.nameLen), QStringLiteral("abc"));
    }

    // 守护 size: 解析的溢出守卫（S5）与多点区间报错（S6）：边界内可表示、
    // 边界上拒绝、天文数字拒绝（改前是 UB）；多打一个点报错而非静默错位
    void search_query_size_overflow_and_range_typos()
    {
        // 8388607tb = (2^23−1)×2^40 = 2^63−2^40：double 精确表示、qint64 可容，
        // 严格大于后 +1 恰卡在可表示上界
        SearchQuery q = parseSearchQuery(QStringLiteral("size:>8388607tb"));
        QVERIFY(q.ok);
        QCOMPARE(q.size.minBytes, 9223370937343148033LL);
        // 8388608tb = 2^63：double→qint64 窄化会越界（UB），守卫拒绝
        q = parseSearchQuery(QStringLiteral("size:>8388608tb"));
        QVERIFY(!q.ok);
        // 天文数字：乘出单位远超 2^63（inf/nan 同被 !(x<y) 挡住）
        q = parseSearchQuery(QStringLiteral("size:>99999999999999999999tb"));
        QVERIFY(!q.ok);
        // 多打一个点：旧实现静默解析成错位区间 [0.1mb, 1mb]，现报错
        q = parseSearchQuery(QStringLiteral("size:1mb...10mb"));
        QVERIFY(!q.ok);
        QVERIFY(q.error.contains(QStringLiteral("区间")));
        // 正常两点区间不受影响
        q = parseSearchQuery(QStringLiteral("size:1mb..10mb"));
        QVERIFY(q.ok);
        QCOMPARE(q.size.minBytes, 1024 * 1024LL);
        QCOMPARE(q.size.maxBytes, 10 * 1024 * 1024LL);
    }
};

int runSearchUsnTests(int argc, char *argv[])
{
    SearchUsnTests test;
    return QTest::qExec(&test, argc, argv);
}

#include "domain_search_usn.moc"
