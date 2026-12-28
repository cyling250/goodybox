// ============================================================
// 域逻辑单元测试：标注画板与绘制（AnnotationCanvas / AnnotationPainter）
// （自 domain_tests.cpp @ e3a41d3 机械拆分：槽体与注释原文搬移，未改逻辑）
// ============================================================
#include "test_common.h"

#include "core/annotation/AnnotationCanvas.h"
#include "core/annotation/AnnotationItem.h"
#include "core/annotation/AnnotationPainter.h"

class AnnotationTests : public QObject
{
    Q_OBJECT

private slots:
    // ---- AnnotationCanvas ----
    void canvas_add_undo_redo()
    {
        AnnotationCanvas c;
        QVERIFY(!c.canUndo());
        QVERIFY(!c.canRedo());

        c.addItem(AnnotationItem{}); // 入撤销栈
        QCOMPARE(c.items.size(), 1);
        QVERIFY(c.canUndo());
        QVERIFY(!c.canRedo()); // 新操作清空重做栈

        c.undo();
        QCOMPARE(c.items.size(), 0);
        QVERIFY(c.canRedo());

        c.redo();
        QCOMPARE(c.items.size(), 1);

        c.undo();
        c.undo(); // 多余撤销应安全无操作
        QCOMPARE(c.items.size(), 0);
    }

    void canvas_interactive_edit()
    {
        AnnotationCanvas c;
        c.addItem(AnnotationItem{});
        QCOMPARE(c.items.size(), 1);

        // 交互式修改：pushSnapshot 后原位替换，一次撤销即回修改前
        c.pushSnapshot();
        AnnotationItem moved{};
        moved.rect = QRectF(10, 10, 30, 30);
        c.setItem(0, moved);
        QCOMPARE(c.items.size(), 1);
        QCOMPARE(c.items[0].rect, QRectF(10, 10, 30, 30));
        c.undo();
        QCOMPARE(c.items.size(), 1);
        QVERIFY(c.items[0].rect.isNull());

        // setItem / removeItem 的越界安全
        c.setItem(5, moved);
        c.removeItem(-1);
        c.removeItem(5);
        QCOMPARE(c.items.size(), 1);
    }

    void canvas_clear_resets_undo()
    {
        AnnotationCanvas c;
        c.addItem(AnnotationItem{});
        c.addItem(AnnotationItem{});
        QVERIFY(c.canUndo());

        c.clear(); // 重新截图：标注与撤销/重做栈一并清空
        QCOMPARE(c.items.size(), 0);
        QVERIFY(!c.canUndo());
        QVERIFY(!c.canRedo());
    }

    void canvas_undo_stack_capped()
    {
        // 撤销栈上限 20 步 FIFO 淘汰（R3 #6）：长会话全量快照不再无界增长
        AnnotationCanvas c;
        AnnotationItem it{};
        it.rect = QRectF(0, 0, 10, 10);
        for (int i = 0; i < 25; ++i)
            c.addItem(it); // 每次入撤销栈

        for (int i = 0; i < 20; ++i) {
            QVERIFY(c.canUndo());
            c.undo();
        }
        QVERIFY(!c.canUndo()); // 最早的 5 个快照已被淘汰（空态不再可回退）
        QCOMPARE(c.items.size(), 5);

        // 重做链完整：上限内淘汰的只是撤销历史，重做仍能回到最新
        for (int i = 0; i < 20; ++i) {
            QVERIFY(c.canRedo());
            c.redo();
        }
        QVERIFY(!c.canRedo());
        QCOMPARE(c.items.size(), 25);
    }

    // ---- AnnotationPainter：马赛克缩放预览帧跳过重采样（R3 #24） ----
    void mosaic_scaled_preview_skips_resample()
    {
        AnnotationItem it{};
        it.type = AnnotationType::Mosaic;
        it.rect = QRectF(0, 0, 100, 100);
        it.mosaicImage = QImage(200, 200, QImage::Format_ARGB32);
        it.mosaicImage.fill(Qt::red);

        // 预览帧（拖拽中间帧）：mosaicImage 保持起始图原样（COW 零拷贝，
        // 绘制端按目标矩形拉伸），不做整幅 SmoothTransformation
        const AnnotationItem preview =
            AnnotationPainter::scaledItem(it, QRectF(0, 0, 50, 50), false, false, true);
        QCOMPARE(preview.mosaicImage.size(), QSize(200, 200));

        // 定稿帧（松手）：随框等比缩放到新边界
        const AnnotationItem finalItem =
            AnnotationPainter::scaledItem(it, QRectF(0, 0, 50, 50), false, false, false);
        QCOMPARE(finalItem.mosaicImage.size(), QSize(100, 100));
    }

    // ---- AnnotationPainter：富文本项可重复绘制（布局缓存路径，R3 #25） ----
    void rich_text_draw_repeated_no_crash()
    {
        AnnotationItem it{};
        it.type = AnnotationType::Text;
        it.html = QStringLiteral("<span style=\"font-size:20px\">Hello <b>World</b></span>");
        it.font = QFont(QStringLiteral("Arial"), 12);
        it.color = Qt::black;
        it.rect = QRectF(0, 0, 200, 40);
        QImage img(200, 40, QImage::Format_ARGB32);
        img.fill(Qt::white);
        QPainter p(&img);
        AnnotationPainter::drawOne(p, it); // 首次：建文档入缓存
        AnnotationPainter::drawOne(p, it); // 再次：命中缓存，输出一致
        p.end();
    }
};

int runAnnotationTests(int argc, char *argv[])
{
    AnnotationTests test;
    return QTest::qExec(&test, argc, argv);
}

#include "domain_annotation.moc"
