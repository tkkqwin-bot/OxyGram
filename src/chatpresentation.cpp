#include "chatpresentation.h"

#include <QApplication>
#include <QFontMetrics>
#include <QLocale>
#include <QPainter>
#include <QStyle>
#include <QTextDocument>
#include <QTextTable>

namespace {

constexpr int kRowInset = 8;
constexpr int kCardPadding = 8;

QColor blend(const QColor &base, const QColor &tint, int percent)
{
    const auto channel = [percent](int a, int b) { return (a * (100 - percent) + b * percent) / 100; };
    return QColor(channel(base.red(), tint.red()), channel(base.green(), tint.green()),
                  channel(base.blue(), tint.blue()));
}

QLinearGradient polish(qreal top, qreal bottom, const QColor &start, const QColor &end)
{
    QLinearGradient gradient(0, top, 0, bottom);
    gradient.setColorAt(0, start);
    gradient.setColorAt(1, end);
    return gradient;
}

QString dayLabel(QDate date)
{
    const QDate today = QDate::currentDate();
    if (date == today) {
        return QStringLiteral("Сегодня");
    }
    if (date == today.addDays(-1)) {
        return QStringLiteral("Вчера");
    }
    return QLocale().toString(date, QStringLiteral("d MMMM yyyy"));
}

}  // namespace

QSize ChatListDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &) const
{
    return {0, qMax(option.decorationSize.height() + 12, option.fontMetrics.height() * 2 + 14)};
}

void ChatListDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    QStyleOptionViewItem opt(option);
    initStyleOption(&opt, index);
    const bool selected = opt.state.testFlag(QStyle::State_Selected);
    const QColor base = opt.palette.color(QPalette::Base);
    const QColor ink = opt.palette.color(QPalette::Text);
    const QColor accent = opt.palette.color(QPalette::Highlight);
    const QColor muted = blend(base, ink, 70);
    const QRect row = opt.rect;

    painter->save();
    painter->setClipRect(row);
    if (selected) {
        const QRectF panel = QRectF(row).adjusted(2.5, 2.5, -2.5, -2.5);
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setPen(blend(base, accent, 65));
        painter->setBrush(polish(panel.top(), panel.bottom(), blend(base, accent, 18), blend(base, accent, 38)));
        painter->drawRoundedRect(panel, 6, 6);
        painter->setPen(blend(base, accent, 28));
        const QRectF inner = panel.adjusted(1, 1, -1, -1);
        painter->drawLine(inner.topLeft() + QPointF(5, 0), inner.topRight() - QPointF(5, 0));
    } else if (opt.state.testFlag(QStyle::State_MouseOver)) {
        painter->fillRect(row, blend(base, accent, 9));
    }
    if (!selected) {
        painter->setPen(blend(base, ink, 10));
        painter->drawLine(row.left() + kRowInset, row.bottom(), row.right() - kRowInset, row.bottom());
    }

    const int avatarWidth = opt.decorationSize.width();
    const auto alignText = Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine;
    opt.icon.paint(painter, row.left() + kRowInset + 2, row.center().y() - opt.decorationSize.height() / 2,
                   avatarWidth, opt.decorationSize.height());
    const int left = row.left() + avatarWidth + 2 * kRowInset + 2;
    const int right = row.right() - kRowInset;
    const int line = opt.fontMetrics.height() + 1;
    const int top = row.top() + (row.height() - 2 * line) / 2;
    const QString time = index.data(ChatTimeRole).toString();
    const int timeWidth = opt.fontMetrics.horizontalAdvance(time);

    painter->setPen(muted);
    painter->setFont(opt.font);
    if (!time.isEmpty()) {
        painter->drawText(QRect(right - timeWidth, top, timeWidth + 1, line), alignText, time);
    }

    const int unread = index.data(ChatUnreadRole).toInt();
    const QString badge = unread > 99 ? QStringLiteral("99+") : QString::number(unread);
    const int badgeWidth = unread > 0 ? opt.fontMetrics.horizontalAdvance(badge) + 12 : 0;
    if (badgeWidth > 0) {
        const QRect badgeRect(right - badgeWidth, top + line, badgeWidth + 1, line);
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setPen(blend(base, accent, 48));
        painter->setBrush(polish(badgeRect.top(), badgeRect.bottom(), blend(base, accent, 19), blend(base, accent, 33)));
        painter->drawRoundedRect(badgeRect, 5, 5);
        painter->setPen(ink);
        painter->drawText(badgeRect, Qt::AlignCenter, badge);
    }

    const auto drawLine = [&](const QString &text, int y, int occupied, const QFont &font, const QColor &color) {
        const int width = qMax(0, right - left - occupied - (occupied > 0 ? kRowInset : 0));
        painter->setFont(font);
        painter->setPen(color);
        painter->drawText(QRect(left, y, width, line), alignText,
                          QFontMetrics(font).elidedText(text, Qt::ElideRight, width));
    };

    QFont titleFont = opt.font;
    titleFont.setBold(unread > 0 || selected);
    drawLine(index.data(ChatTitleRole).toString(), top, timeWidth, titleFont, ink);
    drawLine(index.data(ChatPreviewRole).toString(), top + line, badgeWidth, opt.font, muted);
    if (opt.state.testFlag(QStyle::State_HasFocus)) {
        QStyleOptionFocusRect focus;
        focus.palette = opt.palette;
        focus.state = opt.state | QStyle::State_KeyboardFocusChange;
        focus.rect = row.adjusted(4, 1, -1, -1);
        const auto *style = opt.widget ? opt.widget->style() : QApplication::style();
        style->drawPrimitive(QStyle::PE_FrameFocusRect, &focus, painter, opt.widget);
    }
    painter->restore();
}

ChatTranscript::ChatTranscript(QTextDocument &document, const QPalette &palette, int cardWidth, bool leftWithAvatars)
    : cursor_(&document),
      ink_(palette.color(QPalette::Text)),
      muted_(blend(palette.color(QPalette::Base), ink_, 73)),
      paper_(palette.color(QPalette::Base)),
      accent_(palette.color(QPalette::Highlight)),
      link_(palette.color(QPalette::Link)),
      cardWidth_(cardWidth),
      leftWithAvatars_(leftWithAvatars)
{
    document.setDocumentMargin(16);
    document.setDefaultStyleSheet(QStringLiteral("a { color: %1; }").arg(link_.name()));
    QTextOption options = document.defaultTextOption();
    options.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    document.setDefaultTextOption(options);
}

void ChatTranscript::gap(int height)
{
    QTextBlockFormat block;
    block.setLineHeight(height, QTextBlockFormat::FixedHeight);
    cursor_.setBlockFormat(block);
}

void ChatTranscript::addDay(QDate date)
{
    QTextBlockFormat block;
    block.setAlignment(Qt::AlignHCenter);
    block.setTopMargin(12);
    block.setBottomMargin(7);
    cursor_.insertHtml(QStringLiteral("<span style=\"color:%1; background-color:%2\">&nbsp;&nbsp;<b>%3</b>&nbsp;&nbsp;</span>")
                           .arg(muted_.name(), blend(paper_, accent_, 14).name(), dayLabel(date).toHtmlEscaped()));
    cursor_.setBlockFormat(block);
    cursor_.insertBlock(QTextBlockFormat());
}

void ChatTranscript::addMessage(const MessageCard &message)
{
    gap(message.grouped ? 4 : 11);
    const QFontMetrics metrics(cursor_.document()->defaultFont());
    int contentWidth = qMax(message.mediaWidth, metrics.horizontalAdvance(message.author) + 6);
    for (const QString &line : message.plainText.split(QLatin1Char('\n'))) {
        contentWidth = qMax(contentWidth, metrics.horizontalAdvance(line));
    }
    contentWidth = qMax(contentWidth, metrics.horizontalAdvance(message.quote));
    contentWidth = qMax(contentWidth, metrics.horizontalAdvance(message.time + QLatin1Char(' ') + message.status) + 6);

    const QColor fill = blend(paper_, message.outgoing ? accent_ : ink_, message.outgoing ? 17 : 5);
    const QColor border = blend(fill, message.outgoing ? accent_ : ink_, 22);
    QTextTableFormat format;
    const int width = qMin(cardWidth_, contentWidth + kCardPadding * 2 + 12);
    const bool alignRight = message.outgoing && !leftWithAvatars_;
    format.setAlignment(alignRight ? Qt::AlignRight : Qt::AlignLeft);
    format.setWidth(width + (leftWithAvatars_ ? MessageAvatarGutter : 0));
    format.setCellPadding(kCardPadding);
    format.setCellSpacing(0);
    format.setTopMargin(message.grouped ? 1 : 4);
    if (alignRight) {
        format.setRightMargin(14);
    }
    format.setBorder(leftWithAvatars_ ? 0 : 1);
    format.setBorderStyle(QTextFrameFormat::BorderStyle_Solid);
    format.setBorderBrush(border);
    if (leftWithAvatars_) {
        format.setColumnWidthConstraints({QTextLength(QTextLength::FixedLength, MessageAvatarGutter),
                                          QTextLength(QTextLength::FixedLength, width)});
    }
    auto *table = cursor_.insertTable(1, leftWithAvatars_ ? 2 : 1, format);
    if (leftWithAvatars_) {
        auto gutter = table->cellAt(0, 0);
        auto gutterFormat = gutter.format().toTableCellFormat();
        gutterFormat.setPadding(0);
        gutterFormat.setTopPadding(3);
        gutterFormat.setVerticalAlignment(QTextCharFormat::AlignTop);
        gutter.setFormat(gutterFormat);
        if (!message.avatar.isNull()) {
            const QString name = QStringLiteral("oxy-avatar:%1").arg(message.avatar.cacheKey());
            cursor_.document()->addResource(QTextDocument::ImageResource, QUrl(name), message.avatar);
            QTextImageFormat image;
            image.setName(name);
            image.setWidth(30);
            image.setHeight(30);
            gutter.firstCursorPosition().insertImage(image);
        }
    }
    auto cell = table->cellAt(0, leftWithAvatars_ ? 1 : 0);
    auto cellFormat = cell.format().toTableCellFormat();
    if (leftWithAvatars_) {
        cellFormat.setBorder(1);
        cellFormat.setBorderStyle(QTextFrameFormat::BorderStyle_Solid);
        cellFormat.setBorderBrush(border);
    }
    auto surface = polish(0, 1, blend(fill, paper_, 34), blend(fill, message.outgoing ? accent_ : ink_, 5));
    surface.setCoordinateMode(QGradient::ObjectBoundingMode);
    cellFormat.setBackground(QBrush(surface));
    cell.setFormat(cellFormat);
    auto text = cell.firstCursorPosition();
    text.insertHtml(QStringLiteral("<div style=\"color:%1\">").arg(ink_.name())
                    + (message.author.isEmpty() ? QString()
                       : QStringLiteral("<p style=\"color:%1; margin-bottom:3px\"><b>%2</b></p>")
                             .arg(link_.name(), message.author.toHtmlEscaped()))
                    + (message.quote.isEmpty() ? QString()
                       : QStringLiteral("<p style=\"background-color:%1; color:%2; margin-bottom:6px\">"
                                        "&nbsp;↪&nbsp; %3</p>")
                             .arg(blend(fill, accent_, 15).name(), ink_.name(), message.quote.toHtmlEscaped()))
                    + QStringLiteral("<p style=\"margin:0\">%1</p>").arg(message.bodyHtml)
                    + QStringLiteral("<p align=\"right\" style=\"color:%1; font-size:small; margin-top:3px\">%2 %3</p></div>")
                          .arg(muted_.name(), message.time.toHtmlEscaped(), message.status.toHtmlEscaped()));
    cursor_.movePosition(QTextCursor::End);
    gap(2);
}

void ChatTranscript::showEmpty(bool chatSelected)
{
    QTextBlockFormat block;
    block.setAlignment(Qt::AlignHCenter);
    block.setTopMargin(36);
    cursor_.setBlockFormat(block);
    cursor_.insertHtml(QStringLiteral("<span style=\"color:%1\">%2</span>")
                           .arg(muted_.name(), chatSelected ? QStringLiteral("В этом чате пока нет сообщений")
                                                           : QStringLiteral("Откройте чат из списка слева")));
}
