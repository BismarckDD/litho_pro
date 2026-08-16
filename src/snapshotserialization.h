#pragma once

#include "processmodel.h"

#include <QJsonObject>
#include <QSet>

[[nodiscard]] QJsonObject snapshotToJson(const Snapshot& snapshot);
[[nodiscard]] bool snapshotFromJson(const QJsonObject& object, const QSet<int>& materialIds,
                                    Snapshot* snapshot, QString* error = nullptr);
