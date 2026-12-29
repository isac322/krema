# Recent Files of an Application (PlasmaActivitiesStats)

Verified against Plasma 6.8.4: the headers in `/usr/include/PlasmaActivitiesStats/`, the library's source, and the task
manager's `Backend::recentDocumentActions()` (`plasma-desktop/applets/taskmanager/backend.cpp`). Krema uses it in
`src/models/recentfiles.{h,cpp}` for the dock item context menu.

```cpp
#include <PlasmaActivities/Stats/ResultSet>   // Plasma::ActivitiesStats
namespace Terms = KActivities::Stats::Terms;
using KActivities::Stats::operator|;          // a template, not found through the terms' namespace
const auto query = Terms::UsedResources | Terms::RecentlyUsedFirst | Terms::Agent(app) | Terms::Type::any()
    | Terms::Activity(id) | Terms::Limit(20);
for (const auto &result : KActivities::Stats::ResultSet(query)) { result.url(); result.mimetype(); }
KActivities::Stats::forgetResources(query);   // <PlasmaActivities/Stats/Cleaning>, a D-Bus call that ignores errors
```

- `Agent` is the desktop entry name without `.desktop`.
- `ResultSet` reads SQLite in the calling thread. It keeps one connection **per thread ID** and never removes it.
  `QSqlDatabase` refuses a connection made in another thread, so a new thread that gets an old ID cannot read. Use one
  thread that stays.
- `Terms::Activity::current()` makes a D-Bus call, blocking in a thread without an event loop. Pass the ID that
  `ActivityInfo` of the task manager already knows.
- A query without `Limit` stops at 50 results. `Limit(0)` means no limit (`limitOffsetSuffix()` in `resultset.cpp`).
- Entries of deleted files stay in the database.
- `forgetResources()` sends the URL filter of the query, `*` without one. `kactivitymanagerd` then deletes the scores and events
  of that application and activity, but the matching `ResourceInfo` rows (title and MIME type) of **every** application.
  Plasma's task manager makes this call for all its "Forget Recent ..." entries. Krema calls `DeleteStatsForResource` for each
  entry instead, waits for the answer, and then registers the title and MIME type again for files that another application
  still has. The resource is a pattern: `*` matches anything. Do not escape: `kactivitymanagerd` 6.8 escapes `\` itself, 6.3
  does not. Krema sends `*` for a `\` when it forgets all files of an application.
- `kactivitymanagerd` cannot write after another program has written to its database. Tests must make their history with
  `RegisterResourceEvent` and `RegisterResourceMimetype` on `/ActivityManager/Resources`.
- `KIO::iconNameForUrl()` and the start of `KIO::ApplicationLauncherJob` look at a local file in the calling thread. On a mount
  that does not answer they block.

## Privacy

System Settings > Recent Files writes `kactivitymanagerd-pluginsrc`, group
`Plugin-org.kde.ActivityManager.Resources.Scoring`. `what-to-remember=2` means "do not remember". The task manager then shows
no recent files, although older entries can still be in the database. The other keys (blocked applications, how long to keep
the history) only affect what `kactivitymanagerd` records.
The task manager has no setting of its own for recent files.
