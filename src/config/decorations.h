// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QObject>
#include <QString>

#include <array>
#include <optional>

class KremaSettings;

namespace krema
{

/**
 * How one decoration of a dock icon (a badge, the running indicator, ...) looks
 * and where it sits.
 *
 * `spec` is the stored form: `name=value` pairs separated by semicolons that
 * list only what differs from the default look, so the empty string is the
 * default. A malformed or unknown entry is dropped and leaves its default.
 */
class Decoration : public QObject
{
    Q_OBJECT
    Q_PROPERTY(Kind kind READ kind CONSTANT)
    Q_PROPERTY(QString spec READ spec WRITE setSpec NOTIFY changed)
    Q_PROPERTY(bool shown READ shown WRITE setShown NOTIFY changed)
    Q_PROPERTY(Slot slot READ slot WRITE setSlot NOTIFY changed)
    Q_PROPERTY(Style style READ style WRITE setStyle NOTIFY changed)
    Q_PROPERTY(Background background READ background WRITE setBackground NOTIFY changed)
    /// "#rrggbb", or empty for the automatic color.
    Q_PROPERTY(QString backgroundColor READ backgroundColor WRITE setBackgroundColor NOTIFY changed)
    /// "#rrggbb", or empty for a color that is readable on the background.
    Q_PROPERTY(QString contentColor READ contentColor WRITE setContentColor NOTIFY changed)
    /// Factor on the default size.
    Q_PROPERTY(qreal size READ size WRITE setSize NOTIFY changed)
    /// Font family, or empty for the system font.
    Q_PROPERTY(QString font READ font WRITE setFont NOTIFY changed)
    Q_PROPERTY(int weight READ weight WRITE setWeight NOTIFY changed)
    Q_PROPERTY(Alignment alignment READ alignment WRITE setAlignment NOTIFY changed)

public:
    enum Kind {
        Windows, ///< Open windows of the application
        Badge, ///< Unread notifications and calls for attention
        Status, ///< Icon the application puts on its tray item
        Progress, ///< Progress of a task
        Audio, ///< The application plays audio
    };
    Q_ENUM(Kind)
    static constexpr int KindCount = Audio + 1;

    enum Slot {
        Auto, ///< Follows the dock's screen edge (Windows, Badge, Audio)
        TopLeft,
        Top,
        TopRight,
        Left,
        Right,
        BottomLeft,
        Bottom,
        BottomRight,
    };
    Q_ENUM(Slot)

    enum Style {
        Dots, ///< One dot per window, up to three
        Number,
        Dot,
        Urgent, ///< Only while the application calls for attention
        Icon,
        Bar,
    };
    Q_ENUM(Style)

    enum Background {
        NoBackground,
        Pill,
        Circle,
    };
    Q_ENUM(Background)

    enum Alignment {
        AlignStart,
        AlignCenter,
        AlignEnd,
    };
    Q_ENUM(Alignment)

    static constexpr qreal MinimumSize = 0.7;
    static constexpr qreal MaximumSize = 1.6;

    explicit Decoration(Kind kind, QObject *parent = nullptr);

    [[nodiscard]] Kind kind() const;

    [[nodiscard]] QString spec() const;
    void setSpec(const QString &spec);

    [[nodiscard]] bool shown() const;
    void setShown(bool shown);
    [[nodiscard]] Slot slot() const;
    void setSlot(Slot slot);
    [[nodiscard]] Style style() const;
    void setStyle(Style style);
    [[nodiscard]] Background background() const;
    void setBackground(Background background);
    [[nodiscard]] QString backgroundColor() const;
    void setBackgroundColor(const QString &color);
    [[nodiscard]] QString contentColor() const;
    void setContentColor(const QString &color);
    [[nodiscard]] qreal size() const;
    void setSize(qreal size);
    [[nodiscard]] QString font() const;
    void setFont(const QString &family);
    [[nodiscard]] int weight() const;
    void setWeight(int weight);
    [[nodiscard]] Alignment alignment() const;
    void setAlignment(Alignment alignment);

    Q_INVOKABLE [[nodiscard]] bool allowsSlot(krema::Decoration::Slot slot) const;
    Q_INVOKABLE [[nodiscard]] bool allowsStyle(krema::Decoration::Style style) const;
    /// Whether the current style can be drawn on @p background.
    Q_INVOKABLE [[nodiscard]] bool allowsBackground(krema::Decoration::Background background) const;

Q_SIGNALS:
    void changed();

private:
    struct Look {
        bool shown = true;
        Slot slot = Auto;
        Style style = Dots;
        std::optional<Background> background; ///< Unset: the style's own
        QString backgroundColor;
        QString contentColor;
        qreal size = 1.0;
        QString font;
        int weight = 700;
        Alignment alignment = AlignCenter;

        bool operator==(const Look &) const = default;
    };

    [[nodiscard]] static Look defaultLook(Kind kind);
    [[nodiscard]] Background styleBackground(Style style) const;
    [[nodiscard]] bool allowsBackground(Style style, Background background) const;
    [[nodiscard]] Look parsed(const QString &spec) const;
    void apply(Look look);

    const Kind m_kind;
    Look m_look;
};

/// The decorations of a dock icon: one complete look.
class DecorationSet : public QObject
{
    Q_OBJECT
    Q_PROPERTY(krema::Decoration *windows READ windows CONSTANT)
    Q_PROPERTY(krema::Decoration *badge READ badge CONSTANT)
    Q_PROPERTY(krema::Decoration *status READ status CONSTANT)
    Q_PROPERTY(krema::Decoration *progress READ progress CONSTANT)
    Q_PROPERTY(krema::Decoration *audio READ audio CONSTANT)

public:
    explicit DecorationSet(QObject *parent = nullptr);

    [[nodiscard]] Decoration *windows() const;
    [[nodiscard]] Decoration *badge() const;
    [[nodiscard]] Decoration *status() const;
    [[nodiscard]] Decoration *progress() const;
    [[nodiscard]] Decoration *audio() const;
    Q_INVOKABLE [[nodiscard]] krema::Decoration *at(int kind) const;

    /// Whether both sets look the same. Not observable by itself.
    Q_INVOKABLE [[nodiscard]] bool equals(krema::DecorationSet *other) const;
    Q_INVOKABLE void assign(krema::DecorationSet *other);

private:
    std::array<Decoration *, Decoration::KindCount> m_decorations;
};

/// The user's decorations, kept in sync with @p settings in both directions
/// and owned by it. Also corrects invalid stored values.
DecorationSet *createDecorations(KremaSettings *settings);

/// Makes the `Decoration` and `DecorationSet` types and @p decorations, as the
/// singleton `Decorations`, available to QML.
void registerDecorations(DecorationSet *decorations);

/// Same, for @p settings that no other object exposes.
DecorationSet *registerDecorations(KremaSettings *settings);

/// Copies the badge and indicator settings of older releases into the
/// decoration entries, once; the old entries stay for those releases. Returns
/// whether anything was stored.
bool migrateDecorationSettings(KremaSettings *settings);

} // namespace krema
