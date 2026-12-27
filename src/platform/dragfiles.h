// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QDeadlineTimer>
#include <QList>
#include <QObject>
#include <QUrl>

#include <functional>
#include <optional>

class QWindow;

namespace krema
{

/**
 * The files of one drag from another application, as the user dragged them.
 *
 * Qt answers "text/uri-list" (and with it DropEvent.urls) with the files the
 * document portal returns for the drag's transfer key. The portal follows
 * symbolic links, so a dragged link becomes the file behind it, and the key
 * works only once, so asking while hovering spoils the drop for others.
 *
 * This reads the source's own list instead, without blocking, and redeems the
 * key only at the release, to check that list against the granted files.
 *
 * release() must be called from the drop event: once that returns, Qt tells the
 * source that the drag is over, and the source ends the transfer. This and
 * awaitUrls() are the only waits in the caller's thread, for at most PortalWait.
 *
 * Files are looked at in another thread and with a deadline, so a mount that
 * does not answer refuses the drop instead of stopping the dock. A file that is
 * replaced after the last check, before the caller acts on its path, goes
 * unnoticed, as in any path-based file operation.
 *
 * With several seats Qt does not tell whose drag this is: no files then.
 */
class DragFiles : public QObject
{
    Q_OBJECT

    /// The source's list is still on its way.
    Q_PROPERTY(bool pending READ pending NOTIFY urlsChanged)
    /// What the source lists. Unchecked: for hover feedback only.
    Q_PROPERTY(QList<QUrl> urls READ urls NOTIFY urlsChanged)

public:
    /// Start reading the drag that is over @p window.
    explicit DragFiles(QWindow *window, QObject *parent = nullptr);
    ~DragFiles() override;

    [[nodiscard]] bool pending() const;
    [[nodiscard]] QList<QUrl> urls() const;

    /// What the source lists, for a drop: waits for a list still on its way, for
    /// at most PortalWait.
    [[nodiscard]] Q_INVOKABLE QList<QUrl> awaitUrls();
    /// The drag was dropped here. False if its files cannot be told: the drop
    /// must then not be accepted. Else they are checked and released() follows,
    /// and this object deletes itself either way.
    [[nodiscard]] Q_INVOKABLE bool release();
    /// The drag left: delete this object.
    Q_INVOKABLE void discard();

    /// From the next event on, Qt accepts the drag over @p window as Copy only.
    /// It otherwise names every action of the source, and the compositor then
    /// reports Move while Shift is held, whatever the target prefers.
    static void withholdMove(QWindow *window);
    /// Accept the drag over @p window as Copy now, without waiting for an event.
    static void acceptCopy(QWindow *window);

    /// The entries of a text/uri-list; empty when any line is not a URL, or when
    /// there are more than MaxEntries or twice as many lines.
    static constexpr int MaxEntries = 4096;
    [[nodiscard]] static QList<QUrl> parseUriList(const QByteArray &data);
    /// What the source writes to @p pipe until it closes it; nothing if that is
    /// longer than a transfer key or not complete at @p deadline.
    [[nodiscard]] static QByteArray readKey(int pipe, const QDeadlineTimer &deadline);
    /// Whether the portal @p granted exactly the @p listed files. A listed
    /// symbolic link matches the file it leads to.
    [[nodiscard]] static bool matches(const QList<QUrl> &listed, const QStringList &granted);

    /// Which file is at a path, a link not followed: tells a replaced file.
    struct Identity {
        quint64 device = 0;
        quint64 inode = 0;
        qint64 created = 0;
        bool operator==(const Identity &) const = default;
    };
    /// Nothing for a path that does not exist or a URL that is not local.
    [[nodiscard]] static std::optional<Identity> identity(const QUrl &url);

Q_SIGNALS:
    void urlsChanged();
    /// The dropped files, every one of them checked, or none at all.
    void released(const QList<QUrl> &urls);

private:
    /// Ask the source for @p mimeType; @p done gets nothing if that fails.
    void receive(const QString &mimeType, std::function<void(const QByteArray &)> done);
    /// Ask the portal which files it granted, while the transfer still exists.
    [[nodiscard]] bool redeemKey();
    void check();
    /// Compare with what the portal granted, if it takes part, and with the
    /// files as they were when the drag came in.
    void verify();
    void finish(bool valid);

    QWindow *m_window;
    QList<QUrl> m_urls;
    QList<std::optional<Identity>> m_identities;
    std::optional<QStringList> m_granted;
    std::function<void()> m_readList; ///< Reads what has arrived of the list.
    int m_listPipe = -1; ///< Open until the list is read.
    int m_keyPipe = -1; ///< The transfer key waits in it until the release.
    int m_reading = 0;
    bool m_listRead = false;
    bool m_hasOffer = false;
    bool m_hasPortal = false;
    bool m_released = false;
    bool m_finished = false;
};

} // namespace krema
