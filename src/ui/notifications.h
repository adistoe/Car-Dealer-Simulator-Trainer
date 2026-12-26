// Notifications from the tables: clicks, keys and colors of the rows.
#pragma once
#include <windows.h>

#include <optional>

// Returns nothing if Windows should handle the notification.
std::optional<LRESULT> OnNotify(NMHDR* n);
