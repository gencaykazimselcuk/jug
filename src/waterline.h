#pragma once

#include <QByteArray>
#include <QList>
#include <QPair>
#include <optional>

// Finds the water's surface in a picture of the backlit tank.
namespace Waterline {

// `gray` is one 8-bit strip of the tank, `width` wide, whose first row is the
// full mark and last row the empty mark. `ignore` lists row ranges (in the
// strip) holding a line that is always there, such as the window sill behind.
// Returns how full the tank is, 0 to 1, or nothing when no line can be seen.
std::optional<double> level(const QByteArray &gray, int width, const QList<QPair<int, int>> &ignore = {});

} // namespace Waterline
