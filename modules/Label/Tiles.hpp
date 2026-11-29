//-------------------------------------------------------------------------------------------------
// /Label/Tiles.hpp
// The nModules Project
//
// A grid of the shortcuts in a folder drawn inside a label: each one's icon with its name
// under it; a click opens it. For a start panel's pinned programs.
//
//   <Prefix>Tiles "$LiteStepDir$favorites"   the folder (.lnk, .url, .appref-ms in it)
//   <Prefix>TilesColumns 6                   at most this many per row
//   <Prefix>TilesCellWidth 72  <Prefix>TilesCellHeight 76
//   <Prefix>TilesIconSize 40                 px; the icon sits centred at the top of its cell
//   <Prefix>TilesFont "Segoe UI"  <Prefix>TilesFontSize 10  <Prefix>TilesFontColor #FFFFFFFF
//   <Prefix>TilesHoverColor #33FFFFFF        the cell under the mouse; <Prefix>TilesCornerRadius 6
//   <Prefix>TilesEmptyText "..."             shown when the folder has no shortcut
//   <Prefix>TilesUppercase true              names (and the empty text) in capitals
//   <Prefix>TilesLaunchCommand !bang         run after a shortcut is opened (to close a panel)
//
// The tiles are in name order. Those that do not fit are left out. The folder is looked at
// again every two seconds (its time changes when a shortcut is added or removed), so
// pinning a program from the menu shows here without a reload. The label's overlays are
// the tiles' icons: a label with Tiles must not have overlays of its own.
//-------------------------------------------------------------------------------------------------
#pragma once

#include "TilesLogic.h"

#include "../ModuleKit/IPainter.hpp"
#include "../ModuleKit/Window.hpp"

#include <dwrite.h>
#include <string>
#include <vector>

class Settings;

class Tiles : public IPainter {
public:
  // Returns null when the label has no <Prefix>Tiles.
  static Tiles *Create(Settings *settings, Window *window);
  ~Tiles();

  // Reads the folder again if it changed (or `force`), and lays the tiles out again.
  void Refresh(bool force);

  // Mouse messages of the label. True when the message was a click on a tile (handled).
  bool HandleMouse(UINT message, LPARAM lParam);

  // IPainter
  void Paint(ID2D1RenderTarget *renderTarget) override;
  void DiscardDeviceResources() override;
  HRESULT ReCreateDeviceResources(ID2D1RenderTarget *renderTarget) override;
  void UpdatePosition(D2D1_RECT_F parentPosition) override;
  bool UpdateDWMColor(ARGB newColor, ID2D1RenderTarget *renderTarget) override;

private:
  Tiles();
  void Layout();
  void SetHover(int index);

  struct Item {
    std::wstring path;
    std::wstring name;
  };

  Window *mWindow;
  std::wstring mFolder;
  FILETIME mFolderTime;
  std::vector<Item> mItems;
  std::vector<TilesLogic::Box> mBoxes;  // relative to the label's top left corner
  std::vector<Window::OVERLAY> mIcons;
  D2D1_RECT_F mArea;                    // the label's rectangle, in its window's coordinates
  float mLaidOutWidth, mLaidOutHeight;

  int mColumns;
  float mCellWidth, mCellHeight, mIconSize, mCornerRadius;
  ARGB mFontColor, mHoverColor;
  std::wstring mEmptyText, mLaunchCommand;
  bool mUppercase;
  int mHover;

  IDWriteTextFormat *mFormat;
  ID2D1SolidColorBrush *mTextBrush, *mHoverBrush;
};
