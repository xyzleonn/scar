// The grain mark, wordmark and empty-page drawing.
#pragma once
#include "art.h"
#include <QtWidgets>

namespace brand {

// Grains of `cell` pixels, with the hairline mesh that keeps them reading as dots.
inline QImage grains(const char *const *rows, int side, int cell, bool mesh) {
    static const QRgb red[] = {qRgb(0x43, 0x0f, 0x18), qRgb(0x7a, 0x18, 0x26), qRgb(0xb1, 0x22, 0x35), qRgb(0xff, 0x96, 0xa0)};
    QImage image(side * cell, side * cell, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter p(&image);
    for (int y = 0; y < side; ++y)
        for (int x = 0; x < side; ++x)
            if (const int level = rows[y][x] - '0'; level > 0) p.fillRect(x * cell, y * cell, cell, cell, QColor(red[level - 1]));
    if (mesh) {
        p.setCompositionMode(QPainter::CompositionMode_SourceAtop);
        for (int at = cell - 1; at < side * cell; at += cell) {
            p.fillRect(at, 0, 1, side * cell, QColor(10, 10, 10, 72));
            p.fillRect(0, at, side * cell, 1, QColor(10, 10, 10, 72));
        }
    }
    return image;
}

// The outline has only absolute M, L, H, V, Q and Z.
inline QPainterPath wordmark() {
    QPainterPath path;
    static const QRegularExpression token("[MLHVQZ]|-?[0-9.]+");
    auto found = token.globalMatch(QString::fromLatin1(art::title));
    char command = 'M';
    const auto number = [&found] { return found.next().captured().toDouble(); };
    while (found.hasNext()) {
        const QString next = found.peekNext().captured();
        if (next[0].isLetter()) {
            command = next[0].toLatin1();
            found.next();
            if (command == 'Z') path.closeSubpath();
            continue;
        }
        const QPointF at = path.currentPosition();
        if (command == 'H') path.lineTo(number(), at.y());
        else if (command == 'V') path.lineTo(at.x(), number());
        else {
            const double x = number(), y = number();
            if (command == 'M') {
                path.moveTo(x, y);
                command = 'L';  // further pairs are lines
            }
            else if (command == 'L') path.lineTo(x, y);
            else {
                const double toX = number(), toY = number();
                path.quadTo(x, y, toX, toY);
            }
        }
    }
    path.setFillRule(Qt::WindingFill);
    return path;
}

// The drawing in the lower right of an empty page; nothing when the page is too small for it.
inline void drawEmptyPage(QPainter &p, const QSize &room) {
    static const QImage drawing = grains(art::page, art::pageSide, 2, true);
    const int side = std::min({drawing.width(), room.width() - 24, room.height() - 170});
    if (side < 160) return;
    p.save();
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.setOpacity(0.85);
    p.drawImage(QRect(room.width() - side - 12, room.height() - side - 12, side, side), drawing);
    p.restore();
}

// The mark beside the name in capitals.
struct Header : QWidget {
    explicit Header(int height = 56, QWidget *parent = nullptr) : QWidget(parent) {
        setFixedHeight(height);
        setMinimumWidth(150);
        setAccessibleName("Scar");
    }
    void paintEvent(QPaintEvent *) override {
        static const QImage mark = grains(art::mark, art::markSide, 2, false);
        static const QPainterPath name = wordmark();
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        const int size = height() - 16;
        p.drawImage(QRect(12, 8, size, size), mark);
        const QRectF box = name.boundingRect();
        const double scale = size * 0.6 / box.height();
        p.translate(12 + size + 10, (height() - box.height() * scale) / 2);
        p.scale(scale, scale);
        p.translate(-box.topLeft());
        p.fillPath(name, QColor("#f2f0eb"));
    }
};

}  // namespace brand
