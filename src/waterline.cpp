#include "waterline.h"

#include <QVector>
#include <algorithm>

namespace {

// The strip is read as five columns side by side. The water's surface is
// level, so it shows at the same height in every column; the handle crossing
// the tank is slanted, and a reflection is upright, so neither does.
constexpr int Columns = 5;
// Rows averaged on each side of an edge. The surface is abrupt, a row or two
// deep, where a lamp's glow fades over dozens.
constexpr int Side = 4;
// How far the surface may sit from one column to the next: it tilts a little
// with the camera's angle.
constexpr int Tilt = 4;
// Unlit plastic says nothing. Below the surface the tank may be darker (water
// in shadow) or brighter (the lamp mirrored in it), so the change counts
// either way.
constexpr double Lit = 25, Sharp = 1.25;

} // namespace

std::optional<double> Waterline::level(const QByteArray &gray, int width, const QList<QPair<int, int>> &ignore) {
    if (width < Columns || gray.isEmpty() || gray.size() % width != 0)
        return std::nullopt;
    const int height = int(gray.size() / width);
    const int first = Side + Tilt, last = height - Side - 1 - Tilt;
    if (last <= first)
        return std::nullopt;

    // How abruptly each column's brightness changes across each row.
    const int columnWidth = width / Columns;
    QVector<QVector<double>> sharpness(Columns, QVector<double>(height, 0));
    for (int column = 0; column < Columns; ++column) {
        QVector<double> rows(height, 0);
        for (int y = 0; y < height; ++y) {
            const auto *row = reinterpret_cast<const uchar *>(gray.constData()) + qsizetype(y) * width + column * columnWidth;
            double sum = 0;
            for (int x = 0; x < columnWidth; ++x)
                sum += row[x];
            rows[y] = sum / columnWidth;
        }
        for (int y = Side; y + Side < height; ++y) {
            double above = 0, below = 0;
            for (int i = 1; i <= Side; ++i) {
                above += rows[y - i];
                below += rows[y + i];
            }
            above /= Side;
            below /= Side;
            if (std::max(above, below) >= Lit)
                sharpness[column][y] = (std::max(above, below) + 2) / (std::min(above, below) + 2);
        }
    }

    // Every row within reach of an edge scores the same, so the edge is the
    // middle of the best run, not its first row.
    double best = 0;
    int bestRow = -1, bestEnd = -1;
    for (int y = first; y <= last; ++y) {
        if (std::any_of(ignore.begin(), ignore.end(), [y](const auto &range) { return y >= range.first && y <= range.second; }))
            continue;
        // A streak of glare can hide the surface in one column, so an edge
        // counts for as much as its second weakest column shows of it.
        double seen[Columns];
        for (int column = 0; column < Columns; ++column) {
            const auto from = sharpness[column].begin() + y - Tilt;
            seen[column] = *std::max_element(from, from + 2 * Tilt + 1);
        }
        std::sort(seen, seen + Columns);
        if (seen[1] > best) {
            best = seen[1];
            bestRow = bestEnd = y;
        } else if (seen[1] == best && y == bestEnd + 1) {
            bestEnd = y;
        }
    }
    bestRow = (bestRow + bestEnd) / 2;
    if (best < Sharp)
        return std::nullopt;
    return double(height - 1 - bestRow) / (height - 1);
}
