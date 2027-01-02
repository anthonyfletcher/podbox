/***************************************************************************
 * PodBox Installer
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This software is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY
 * KIND, either express or implied.
 ****************************************************************************/

#include <QApplication>
#include <QPalette>
#include <QProxyStyle>
#include <QPushButton>
#include <QStyleFactory>
#include <QStyleOptionButton>

#include "podboxstyle.h"

namespace PodboxStyle {

static const QColor orange(0xfe, 0x50, 0x00);

/* Upstream's forms and code put an icon on nearly every button, some after
 * the button is shown, so they are dropped where buttons are drawn. */
class Style : public QProxyStyle
{
    public:
        Style() : QProxyStyle(QStyleFactory::create("Fusion")) {}

        void drawControl(ControlElement element, const QStyleOption* option,
                         QPainter* painter,
                         const QWidget* widget = nullptr) const override
        {
            const QStyleOptionButton* button =
                qstyleoption_cast<const QStyleOptionButton*>(option);
            if(button && (element == CE_PushButtonLabel
                          || element == CE_CheckBoxLabel
                          || element == CE_RadioButtonLabel)) {
                QStyleOptionButton plain(*button);
                plain.icon = QIcon();
                plain.iconSize = QSize();
                QProxyStyle::drawControl(element, &plain, painter, widget);
                return;
            }
            QProxyStyle::drawControl(element, option, painter, widget);
        }
};

void apply(QApplication& app)
{
    app.setStyle(new Style);
    app.setAttribute(Qt::AA_DontShowIconsInMenus);

    QPalette palette = app.palette();
    palette.setColor(QPalette::Highlight, orange);
    palette.setColor(QPalette::HighlightedText, Qt::white);
    palette.setColor(QPalette::Accent, orange);
    app.setPalette(palette);

    app.setStyleSheet(
        "QPushButton[primary=\"true\"] {"
        "  background: #fe5000; color: white; border: none;"
        "  border-radius: 6px; padding: 8px 24px; font-weight: 600; }"
        "QPushButton[primary=\"true\"]:hover { background: #ff6a26; }"
        "QPushButton[primary=\"true\"]:pressed { background: #d94400; }"
        "QPushButton[primary=\"true\"]:disabled {"
        "  background: palette(midlight); color: palette(mid); }");
}

void setPrimary(QPushButton* button)
{
    /* A button styled by the style sheet draws its own icon */
    button->setIcon(QIcon());
    button->setProperty("primary", true);
    button->style()->unpolish(button);
    button->style()->polish(button);
}

}
