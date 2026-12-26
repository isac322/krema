// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "decorations.h"

#include <QRegularExpression>
#include <QStringList>

#include <algorithm>
#include <cmath>
#include <utility>

using namespace Qt::StringLiterals;

namespace krema
{

namespace
{
// Far above what a valid spec needs; longer ones are not worth parsing.
constexpr qsizetype kMaxSpecLength = 512;
constexpr qsizetype kMaxFontLength = 64;

template<typename Enum>
struct Word {
    Enum value;
    QLatin1StringView word;
};

constexpr Word<Decoration::Slot> kSlots[] = {
    {Decoration::Auto, "auto"_L1},
    {Decoration::TopLeft, "top-left"_L1},
    {Decoration::Top, "top"_L1},
    {Decoration::TopRight, "top-right"_L1},
    {Decoration::Left, "left"_L1},
    {Decoration::Right, "right"_L1},
    {Decoration::BottomLeft, "bottom-left"_L1},
    {Decoration::Bottom, "bottom"_L1},
    {Decoration::BottomRight, "bottom-right"_L1},
};
constexpr Word<Decoration::Style> kStyles[] = {
    {Decoration::Dots, "dots"_L1},
    {Decoration::Number, "number"_L1},
    {Decoration::Dot, "dot"_L1},
    {Decoration::Urgent, "urgent"_L1},
    {Decoration::Icon, "icon"_L1},
    {Decoration::Bar, "bar"_L1},
};
constexpr Word<Decoration::Background> kBackgrounds[] = {
    {Decoration::NoBackground, "none"_L1},
    {Decoration::Pill, "pill"_L1},
    {Decoration::Circle, "circle"_L1},
};
constexpr Word<Decoration::Alignment> kAlignments[] = {
    {Decoration::AlignStart, "start"_L1},
    {Decoration::AlignCenter, "center"_L1},
    {Decoration::AlignEnd, "end"_L1},
};

template<typename Enum, std::size_t N>
std::optional<Enum> fromWord(const Word<Enum> (&words)[N], QStringView text)
{
    const auto it = std::ranges::find_if(words, [text](const auto &entry) {
        return text == entry.word;
    });
    return it != std::end(words) ? std::optional(it->value) : std::nullopt;
}

template<typename Enum, std::size_t N>
QLatin1StringView toWord(const Word<Enum> (&words)[N], Enum value)
{
    return std::ranges::find(words, value, &Word<Enum>::value)->word;
}

/// @p text as "#rrggbb", or empty if it is no opaque hex color.
QString normalizedColor(const QString &text)
{
    static const QRegularExpression hex(u"^#(?:[0-9a-fA-F]{3}|[0-9a-fA-F]{6})$"_s, QRegularExpression::DontCaptureOption);
    const QString color = text.trimmed().toLower();
    if (!hex.match(color).hasMatch()) {
        return {};
    }
    if (color.size() == 7) {
        return color;
    }
    const QChar rgb[] = {u'#', color[1], color[1], color[2], color[2], color[3], color[3]};
    return QString(rgb, std::size(rgb));
}

bool isValidFont(const QString &family)
{
    return family.size() <= kMaxFontLength && family == family.trimmed() && std::ranges::all_of(family, [](QChar c) {
               return c.isPrint() && c != u';' && c != u'=';
           });
}

/// Rounded, so that a value survives being stored.
qreal roundedSize(qreal size)
{
    return std::round(size * 100.0) / 100.0;
}

constexpr bool isValidWeight(int weight)
{
    return weight >= 100 && weight <= 900;
}
} // namespace

Decoration::Decoration(Kind kind, QObject *parent)
    : QObject(parent)
    , m_kind(kind)
    , m_look(defaultLook(kind))
{
}

Decoration::Look Decoration::defaultLook(Kind kind)
{
    Look look;
    switch (kind) {
    case Windows:
        look.slot = Auto;
        look.style = Dots;
        break;
    case Badge:
        look.slot = TopRight;
        look.style = Number;
        break;
    case Status:
        look.slot = BottomRight;
        look.style = Icon;
        break;
    case Progress:
        look.slot = Bottom;
        look.style = Bar;
        break;
    case Audio:
        look.slot = Auto;
        look.style = Icon;
        break;
    }
    return look;
}

bool Decoration::allowsSlot(Slot slot) const
{
    return slot != Auto || m_kind == Windows || m_kind == Badge || m_kind == Audio;
}

bool Decoration::allowsStyle(Style style) const
{
    switch (m_kind) {
    case Windows:
        return style == Dots || style == Number;
    case Badge:
        return style == Number || style == Dot || style == Urgent;
    case Status:
        return style == Icon || style == Urgent;
    case Progress:
        return style == Bar || style == Number;
    case Audio:
        return style == Icon;
    }
    return false;
}

Decoration::Background Decoration::styleBackground(Style style) const
{
    switch (m_kind) {
    case Windows:
        return style == Number ? Pill : NoBackground;
    case Badge:
    case Audio:
        return Circle;
    case Status:
        return NoBackground;
    case Progress:
        return Pill;
    }
    return NoBackground;
}

bool Decoration::allowsBackground(Style style, Background background) const
{
    switch (m_kind) {
    case Windows:
    case Progress:
        return style == Number || background != Circle;
    case Badge:
        // A dot is its own background.
        return style == Number || background == Circle;
    case Status:
    case Audio:
        return background != Pill;
    }
    return false;
}

bool Decoration::allowsBackground(Background background) const
{
    return allowsBackground(m_look.style, background);
}

Decoration::Look Decoration::parsed(const QString &spec) const
{
    Look look = defaultLook(m_kind);
    if (spec.size() > kMaxSpecLength) {
        return look;
    }
    std::optional<Background> background;
    for (const QStringView entry : QStringView(spec).split(u';', Qt::SkipEmptyParts)) {
        const qsizetype separator = entry.indexOf(u'=');
        if (separator < 0) {
            continue;
        }
        const QStringView name = entry.first(separator).trimmed();
        const QString value = entry.sliced(separator + 1).trimmed().toString();
        if (name == "shown"_L1) {
            look.shown = value != "false"_L1;
        } else if (name == "slot"_L1) {
            const auto slot = fromWord(kSlots, value);
            look.slot = slot && allowsSlot(*slot) ? *slot : look.slot;
        } else if (name == "style"_L1) {
            const auto style = fromWord(kStyles, value);
            look.style = style && allowsStyle(*style) ? *style : look.style;
        } else if (name == "background"_L1) {
            background = fromWord(kBackgrounds, value);
        } else if (name == "background-color"_L1) {
            look.backgroundColor = normalizedColor(value);
        } else if (name == "color"_L1) {
            look.contentColor = normalizedColor(value);
        } else if (name == "size"_L1) {
            bool ok = false;
            const double size = value.toDouble(&ok);
            // Written so that NaN fails.
            look.size = ok && size >= MinimumSize && size <= MaximumSize ? roundedSize(size) : look.size;
        } else if (name == "font"_L1) {
            look.font = isValidFont(value) ? value : QString();
        } else if (name == "weight"_L1) {
            bool ok = false;
            const int weight = value.toInt(&ok);
            look.weight = ok && isValidWeight(weight) ? weight : look.weight;
        } else if (name == "align"_L1) {
            look.alignment = fromWord(kAlignments, value).value_or(look.alignment);
        }
    }
    // After the loop: the style decides which backgrounds there are.
    if (background && *background != styleBackground(look.style) && allowsBackground(look.style, *background)) {
        look.background = background;
    }
    return look;
}

QString Decoration::spec() const
{
    const Look standard = defaultLook(m_kind);
    QStringList entries;
    const auto add = [&entries](QLatin1StringView name, const auto &value) {
        entries.append(name + u'=' + value);
    };
    if (!m_look.shown) {
        add("shown"_L1, "false"_L1);
    }
    if (m_look.slot != standard.slot) {
        add("slot"_L1, toWord(kSlots, m_look.slot));
    }
    if (m_look.style != standard.style) {
        add("style"_L1, toWord(kStyles, m_look.style));
    }
    if (m_look.background) {
        add("background"_L1, toWord(kBackgrounds, *m_look.background));
    }
    if (!m_look.backgroundColor.isEmpty()) {
        add("background-color"_L1, m_look.backgroundColor);
    }
    if (!m_look.contentColor.isEmpty()) {
        add("color"_L1, m_look.contentColor);
    }
    if (m_look.size != standard.size) {
        add("size"_L1, QString::number(m_look.size));
    }
    if (!m_look.font.isEmpty()) {
        add("font"_L1, m_look.font);
    }
    if (m_look.weight != standard.weight) {
        add("weight"_L1, QString::number(m_look.weight));
    }
    if (m_look.alignment != standard.alignment) {
        add("align"_L1, toWord(kAlignments, m_look.alignment));
    }
    return entries.join(u';');
}

void Decoration::apply(Look look)
{
    if (look != m_look) {
        m_look = std::move(look);
        Q_EMIT changed();
    }
}

Decoration::Kind Decoration::kind() const
{
    return m_kind;
}

void Decoration::setSpec(const QString &spec)
{
    apply(parsed(spec));
}

bool Decoration::shown() const
{
    return m_look.shown;
}

void Decoration::setShown(bool shown)
{
    Look look = m_look;
    look.shown = shown;
    apply(std::move(look));
}

Decoration::Slot Decoration::slot() const
{
    return m_look.slot;
}

void Decoration::setSlot(Slot slot)
{
    if (allowsSlot(slot)) {
        Look look = m_look;
        look.slot = slot;
        apply(std::move(look));
    }
}

Decoration::Style Decoration::style() const
{
    return m_look.style;
}

void Decoration::setStyle(Style style)
{
    if (allowsStyle(style)) {
        Look look = m_look;
        look.style = style;
        if (look.background && (*look.background == styleBackground(style) || !allowsBackground(style, *look.background))) {
            look.background.reset();
        }
        apply(std::move(look));
    }
}

Decoration::Background Decoration::background() const
{
    return m_look.background.value_or(styleBackground(m_look.style));
}

void Decoration::setBackground(Background background)
{
    if (allowsBackground(background)) {
        Look look = m_look;
        look.background = background == styleBackground(look.style) ? std::nullopt : std::optional(background);
        apply(std::move(look));
    }
}

QString Decoration::backgroundColor() const
{
    return m_look.backgroundColor;
}

void Decoration::setBackgroundColor(const QString &color)
{
    Look look = m_look;
    look.backgroundColor = normalizedColor(color);
    apply(std::move(look));
}

QString Decoration::contentColor() const
{
    return m_look.contentColor;
}

void Decoration::setContentColor(const QString &color)
{
    Look look = m_look;
    look.contentColor = normalizedColor(color);
    apply(std::move(look));
}

qreal Decoration::size() const
{
    return m_look.size;
}

void Decoration::setSize(qreal size)
{
    if (std::isfinite(size)) {
        Look look = m_look;
        look.size = roundedSize(std::clamp(size, MinimumSize, MaximumSize));
        apply(std::move(look));
    }
}

QString Decoration::font() const
{
    return m_look.font;
}

void Decoration::setFont(const QString &family)
{
    if (isValidFont(family)) {
        Look look = m_look;
        look.font = family;
        apply(std::move(look));
    }
}

int Decoration::weight() const
{
    return m_look.weight;
}

void Decoration::setWeight(int weight)
{
    if (isValidWeight(weight)) {
        Look look = m_look;
        look.weight = weight;
        apply(std::move(look));
    }
}

Decoration::Alignment Decoration::alignment() const
{
    return m_look.alignment;
}

void Decoration::setAlignment(Alignment alignment)
{
    Look look = m_look;
    look.alignment = alignment;
    apply(std::move(look));
}

DecorationSet::DecorationSet(QObject *parent)
    : QObject(parent)
{
    for (int kind = 0; kind < Decoration::KindCount; ++kind) {
        m_decorations[kind] = new Decoration(static_cast<Decoration::Kind>(kind), this);
    }
}

Decoration *DecorationSet::windows() const
{
    return m_decorations[Decoration::Windows];
}

Decoration *DecorationSet::badge() const
{
    return m_decorations[Decoration::Badge];
}

Decoration *DecorationSet::status() const
{
    return m_decorations[Decoration::Status];
}

Decoration *DecorationSet::progress() const
{
    return m_decorations[Decoration::Progress];
}

Decoration *DecorationSet::audio() const
{
    return m_decorations[Decoration::Audio];
}

Decoration *DecorationSet::at(int kind) const
{
    return kind >= 0 && kind < Decoration::KindCount ? m_decorations[kind] : nullptr;
}

bool DecorationSet::equals(DecorationSet *other) const
{
    return other && std::ranges::equal(m_decorations, other->m_decorations, {}, &Decoration::spec, &Decoration::spec);
}

void DecorationSet::assign(DecorationSet *other)
{
    if (other) {
        for (int kind = 0; kind < Decoration::KindCount; ++kind) {
            m_decorations[kind]->setSpec(other->m_decorations[kind]->spec());
        }
    }
}

} // namespace krema
