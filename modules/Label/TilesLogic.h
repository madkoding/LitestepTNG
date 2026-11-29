// The arithmetic and the naming of a label's grid of shortcuts (<Prefix>Tiles).
// Standard library only: tools\tests\tiles_logic_test.cpp builds it with g++ or zig.
#if !defined(TILESLOGIC_H)
#define TILESLOGIC_H

#include <string>
#include <vector>

namespace TilesLogic {
    // True for a file the grid shows: a shortcut (.lnk, .url, .appref-ms). Case does not
    // matter; desktop.ini and other files are left out.
    bool IsTileFile(const std::wstring& fileName);

    // The name under a tile: the file name without its extension and without the
    // " - Shortcut" Windows adds in some languages ("Code - Acceso directo.lnk" -> "Code").
    std::wstring DisplayName(const std::wstring& fileName);

    // Alphabetical order ignoring case (A-Z only; other letters compare as they are).
    bool NameLess(const std::wstring& a, const std::wstring& b);

    // Sorts names with NameLess, keeping the order of names that compare equal.
    void SortByName(std::vector<std::wstring>& names);

    struct Box {
        float left, top, right, bottom;
    };

    // The cells of `count` tiles in a box `width` x `height` whose top left corner is 0,0.
    //   cellWidth x cellHeight: the size of a cell; columns: at most this many per row
    //   (fewer when the box is narrower). Rows go down while whole cells fit; tiles that
    //   do not fit are left out, so the result may be shorter than `count`. The grid is
    //   centred horizontally in the box.
    std::vector<Box> Grid(int count, float width, float height, float cellWidth, float cellHeight,
                          int columns);

    // The index of the box that holds x, y, or -1.
    int HitTest(const std::vector<Box>& boxes, float x, float y);
}

#endif // TILESLOGIC_H
