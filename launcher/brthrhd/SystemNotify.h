// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QString>
#include <functional>

/**
 * Desktop notifications (the ones the operating system shows in a corner of the screen).
 * Linux: the freedesktop notification service over D-Bus. Windows / macOS: a tray icon's message.
 */
namespace SystemNotify {
/** Shows a notification; `onClick` runs when the person clicks it (if the system reports clicks). */
void show(const QString& title, const QString& body, std::function<void()> onClick = {});
}  // namespace SystemNotify
