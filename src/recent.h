// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "answers.h"

// The recent files for the search of the desktop, as the window left them in the settings. No file is opened or looked for.
class RecentFiles : public Source
{
public:
    QList<Found> match(const QString &words, int most) const override;
    QList<Found> recent(int most) const override;
    void run(const QString &id, const QString &action, const QString &token) override;
};
