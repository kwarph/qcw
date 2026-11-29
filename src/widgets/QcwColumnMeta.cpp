// SPDX-FileCopyrightText: 2026 Cheng Lei <kwarph@users.noreply.github.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "QcwColumnMeta.h"

#include <QStringList>

QT_BEGIN_NAMESPACE

QString QcwColumnMeta::toString() const
{
    QString escapedName = name;
    escapedName.replace(QLatin1Char(' '), QLatin1Char('\1'));

    return QStringLiteral("%1 %2 %3").arg(escapedName).arg(visibleColumn).arg(visible);
}

QcwColumnMeta QcwColumnMeta::fromString(const QString& text)
{
    QcwColumnMeta record;

    const auto fields = text.split(QLatin1Char(' '));
    if (fields.size() != 3)
    {
        return record;
    }

    record.name = fields[0];
    record.name.replace(QLatin1Char('\1'), QLatin1Char(' '));

    bool ok = false;
    const int visibleColumn = fields[1].toInt(&ok);
    if (ok)
    {
        record.visibleColumn = visibleColumn;
    }

    const int visible = fields[2].toInt(&ok);
    if (ok)
    {
        record.visible = visible != 0;
    }

    return record;
}

QT_END_NAMESPACE
