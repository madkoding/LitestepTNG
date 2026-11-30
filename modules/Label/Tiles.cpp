//-------------------------------------------------------------------------------------------------
// /Label/Tiles.cpp
// The nModules Project
//-------------------------------------------------------------------------------------------------
#include "Tiles.hpp"

#include "../ModuleKit/LiteStep.h"
#include "../ModuleKit/Settings.hpp"
#include "../ModuleKit/Color.h"
#include "../ModuleKit/Factories.h"
#include "../ModuleKit/LiteralColorVal.hpp"

#include <shellapi.h>
#include <commoncontrols.h>
#include <windowsx.h>
#include <algorithm>
#include <vector>
#include <memory>

namespace {
  ARGB ReadColor(Settings *settings, LPCWSTR key, ARGB fallback) {
    LiteralColorVal defaultColor(fallback);
    std::unique_ptr<IColorVal> color(settings->GetColor(key, &defaultColor));
    return color ? color->Evaluate() : fallback;
  }

  void MakeBrush(ID2D1RenderTarget *renderTarget, ARGB color, ID2D1SolidColorBrush **brush) {
    SAFERELEASE(*brush);
    if ((color >> 24) != 0) {
      renderTarget->CreateSolidColorBrush(Color::ARGBToD2D(color), brush);
    }
  }

  // True when every visible pixel of a 32-bit icon lies inside its top-left corner x corner
  // square: what the jumbo list gives for a program that has no large icon.
  bool OnlyInCorner(HICON icon, int corner) {
    ICONINFO ii = {};
    if (!GetIconInfo(icon, &ii)) {
      return false;
    }
    bool result = false;
    BITMAP bm = {};
    if (ii.hbmColor && GetObject(ii.hbmColor, sizeof(bm), &bm) && bm.bmWidth > corner) {
      BITMAPINFO bi = {};
      bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
      bi.bmiHeader.biWidth = bm.bmWidth;
      bi.bmiHeader.biHeight = -bm.bmHeight;
      bi.bmiHeader.biPlanes = 1;
      bi.bmiHeader.biBitCount = 32;
      bi.bmiHeader.biCompression = BI_RGB;
      std::vector<DWORD> px(size_t(bm.bmWidth) * bm.bmHeight);
      HDC dc = GetDC(nullptr);
      if (GetDIBits(dc, ii.hbmColor, 0, bm.bmHeight, px.data(), &bi, DIB_RGB_COLORS)) {
        result = true;
        for (int y = 0; y < bm.bmHeight && result; ++y) {
          for (int x = 0; x < bm.bmWidth; ++x) {
            if ((x >= corner || y >= corner) && (px[size_t(y) * bm.bmWidth + x] >> 24) != 0) {
              result = false;
              break;
            }
          }
        }
      }
      ReleaseDC(nullptr, dc);
    }
    if (ii.hbmColor) DeleteObject(ii.hbmColor);
    if (ii.hbmMask) DeleteObject(ii.hbmMask);
    return result;
  }

  // The icon Explorer shows for a file (a shortcut: its target's, without the arrow), at
  // least `size` px when Windows has one that large. The caller destroys it.
  HICON ShellIcon(const std::wstring &path, int size) {
    SHFILEINFOW info = {};
    if (!SHGetFileInfoW(path.c_str(), 0, &info, sizeof(info), SHGFI_SYSICONINDEX)) {
      return nullptr;
    }
    // Jumbo (256) only when it is needed: a program with small icons only comes out of the
    // jumbo list as a 32 px icon in the corner of an empty square. At a UI scale of 200 %
    // every tile needs more than 48 px, so such an icon falls back to the 48 px one.
    HICON icon = nullptr;
    if (size > 48) {
      IImageList *list = nullptr;
      if (SUCCEEDED(SHGetImageList(SHIL_JUMBO, IID_PPV_ARGS(&list)))) {
        list->GetIcon(info.iIcon, ILD_TRANSPARENT, &icon);
        list->Release();
      }
      if (icon && OnlyInCorner(icon, 48)) {
        DestroyIcon(icon);
        icon = nullptr;
      }
    }
    if (!icon) {
      IImageList *list = nullptr;
      if (SUCCEEDED(SHGetImageList(SHIL_EXTRALARGE, IID_PPV_ARGS(&list)))) {
        list->GetIcon(info.iIcon, ILD_TRANSPARENT, &icon);
        list->Release();
      }
    }
    return icon;
  }

  bool FolderTime(const std::wstring &folder, FILETIME *time) {
    WIN32_FILE_ATTRIBUTE_DATA data = {};
    if (!GetFileAttributesExW(folder.c_str(), GetFileExInfoStandard, &data)) {
      return false;
    }
    *time = data.ftLastWriteTime;
    return true;
  }
}


Tiles::Tiles()
  : mWindow(nullptr)
  , mLaidOutWidth(-1.0f), mLaidOutHeight(-1.0f)
  , mColumns(6)
  , mCellWidth(72.0f), mCellHeight(76.0f), mIconSize(40.0f), mCornerRadius(6.0f)
  , mFontColor(0xFFFFFFFF), mHoverColor(0x33FFFFFF)
  , mHover(-1)
  , mUppercase(false)
  , mFormat(nullptr), mTextBrush(nullptr), mHoverBrush(nullptr)
{
  mFolderTime = {};
  mArea = D2D1::RectF();
}


Tiles::~Tiles() {
  // The icons belong to the window, which may outlive this object.
  if (mWindow) {
    for (Window::OVERLAY &icon : mIcons) {
      mWindow->RemoveOverlay(icon);
    }
  }
  DiscardDeviceResources();
  SAFERELEASE(mFormat);
}


Tiles *Tiles::Create(Settings *settings, Window *window) {
  WCHAR folder[MAX_PATH];
  settings->GetString(L"Tiles", folder, _countof(folder), L"");
  if (folder[0] == L'\0' || !window) {
    return nullptr;
  }

  Tiles *tiles = new Tiles();
  tiles->mWindow = window;
  tiles->mFolder = folder;
  while (!tiles->mFolder.empty() && (tiles->mFolder.back() == L'\\' || tiles->mFolder.back() == L'/')) {
    tiles->mFolder.pop_back();
  }
  tiles->mColumns = (std::max)(1, settings->GetInt(L"TilesColumns", 6));
  tiles->mCellWidth = (std::max)(8.0f, settings->GetFloat(L"TilesCellWidth", 72.0f));
  tiles->mCellHeight = (std::max)(8.0f, settings->GetFloat(L"TilesCellHeight", 76.0f));
  tiles->mIconSize = (std::max)(8.0f, settings->GetFloat(L"TilesIconSize", 40.0f));
  tiles->mCornerRadius = (std::max)(0.0f, settings->GetFloat(L"TilesCornerRadius", 6.0f));
  tiles->mFontColor = ReadColor(settings, L"TilesFontColor", 0xFFFFFFFF);
  tiles->mHoverColor = ReadColor(settings, L"TilesHoverColor", 0x33FFFFFF);

  WCHAR buf[MAX_LINE_LENGTH];
  tiles->mUppercase = settings->GetBool(L"TilesUppercase", false);
  settings->GetString(L"TilesEmptyText", buf, _countof(buf), L"");
  if (tiles->mUppercase) {
    CharUpperW(buf);
  }
  tiles->mEmptyText = buf;
  settings->GetLine(L"TilesLaunchCommand", buf, _countof(buf), L"");
  tiles->mLaunchCommand = buf;

  WCHAR font[MAX_PATH];
  settings->GetString(L"TilesFont", font, _countof(font), L"Segoe UI");
  const float fontSize = (std::max)(4.0f, settings->GetFloat(L"TilesFontSize", 10.0f));
  IDWriteFactory *factory = nullptr;
  if (SUCCEEDED(Factories::GetDWriteFactory(reinterpret_cast<LPVOID*>(&factory))) && factory &&
      SUCCEEDED(factory->CreateTextFormat(font, nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL, fontSize, L"", &tiles->mFormat))) {
    tiles->mFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    tiles->mFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    tiles->mFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    IDWriteInlineObject *ellipsis = nullptr;
    if (SUCCEEDED(factory->CreateEllipsisTrimmingSign(tiles->mFormat, &ellipsis))) {
      DWRITE_TRIMMING trimming = { DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0 };
      tiles->mFormat->SetTrimming(&trimming, ellipsis);
      ellipsis->Release();
    }
  }
  return tiles;
}


void Tiles::Refresh(bool force) {
  FILETIME time = {};
  const bool exists = FolderTime(mFolder, &time);
  if (!force && exists && CompareFileTime(&time, &mFolderTime) == 0) {
    // Same folder; lay out again only if the label changed size.
    if (mArea.right - mArea.left != mLaidOutWidth || mArea.bottom - mArea.top != mLaidOutHeight) {
      Layout();
    }
    return;
  }
  mFolderTime = time;

  std::vector<std::wstring> files;
  WIN32_FIND_DATAW found;
  HANDLE search = exists ? FindFirstFileW((mFolder + L"\\*").c_str(), &found) : INVALID_HANDLE_VALUE;
  if (search != INVALID_HANDLE_VALUE) {
    do {
      if ((found.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_HIDDEN)) == 0 &&
          TilesLogic::IsTileFile(found.cFileName)) {
        files.push_back(found.cFileName);
      }
    } while (FindNextFileW(search, &found));
    FindClose(search);
  }

  mItems.clear();
  for (const std::wstring &file : files) {
    std::wstring name = TilesLogic::DisplayName(file);
    if (mUppercase && !name.empty()) {
      CharUpperBuffW(&name[0], DWORD(name.size()));
    }
    mItems.push_back(Item{ mFolder + L"\\" + file, name });
  }
  std::stable_sort(mItems.begin(), mItems.end(), [] (const Item &a, const Item &b) {
    return TilesLogic::NameLess(a.name, b.name);
  });
  Layout();
}


void Tiles::Layout() {
  Window::UpdateLock lock(mWindow);
  for (Window::OVERLAY &icon : mIcons) {
    mWindow->RemoveOverlay(icon);
  }
  mIcons.clear();
  mHover = -1;

  const float width = mArea.right - mArea.left, height = mArea.bottom - mArea.top;
  mLaidOutWidth = width;
  mLaidOutHeight = height;
  mBoxes = TilesLogic::Grid(int(mItems.size()), width, height, mCellWidth, mCellHeight, mColumns);

  const int wanted = int(mIconSize * mWindow->GetScale() + 0.5f);
  for (size_t i = 0; i < mBoxes.size(); ++i) {
    const TilesLogic::Box &box = mBoxes[i];
    const float left = box.left + (mCellWidth - mIconSize) / 2.0f, top = box.top + 8.0f;
    if (HICON icon = ShellIcon(mItems[i].path, wanted)) {
      mIcons.push_back(mWindow->AddOverlay(D2D1::RectF(left, top, left + mIconSize, top + mIconSize), icon));
      DestroyIcon(icon);
    }
  }
  mWindow->Repaint();
}


void Tiles::SetHover(int index) {
  if (index != mHover) {
    mHover = index;
    mWindow->Repaint();
  }
}


bool Tiles::HandleMouse(UINT message, LPARAM lParam) {
  const float x = float(GET_X_LPARAM(lParam)) - mArea.left, y = float(GET_Y_LPARAM(lParam)) - mArea.top;
  switch (message) {
  case WM_MOUSEMOVE:
    SetHover(TilesLogic::HitTest(mBoxes, x, y));
    return false;

  case WM_MOUSELEAVE:
    SetHover(-1);
    return false;

  case WM_LBUTTONUP: {
    const int index = TilesLogic::HitTest(mBoxes, x, y);
    if (index < 0 || size_t(index) >= mItems.size()) {
      return false;
    }
    // On its own thread (LSExecuteEx): a slow program must not stall the shell.
    LiteStep::LSExecuteEx(nullptr, L"open", mItems[size_t(index)].path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    SetHover(-1);
    if (!mLaunchCommand.empty()) {
      LiteStep::LSExecute(nullptr, mLaunchCommand.c_str(), SW_SHOWNORMAL);
    }
    return true;
  }
  }
  return false;
}


void Tiles::Paint(ID2D1RenderTarget *renderTarget) {
  if (!mFormat) {
    return;
  }
  if (mBoxes.empty()) {
    if (!mEmptyText.empty() && mTextBrush) {
      renderTarget->DrawText(mEmptyText.c_str(), UINT32(mEmptyText.size()), mFormat,
        D2D1::RectF(mArea.left, (mArea.top + mArea.bottom) / 2.0f - 10.0f, mArea.right, mArea.bottom), mTextBrush);
    }
    return;
  }

  for (size_t i = 0; i < mBoxes.size(); ++i) {
    const TilesLogic::Box &box = mBoxes[i];
    const D2D1_RECT_F cell = D2D1::RectF(mArea.left + box.left, mArea.top + box.top,
      mArea.left + box.right, mArea.top + box.bottom);
    if (int(i) == mHover && mHoverBrush) {
      renderTarget->FillRoundedRectangle(D2D1::RoundedRect(
        D2D1::RectF(cell.left + 2.0f, cell.top + 2.0f, cell.right - 2.0f, cell.bottom - 2.0f),
        mCornerRadius, mCornerRadius), mHoverBrush);
    }
    if (mTextBrush) {
      const std::wstring &name = mItems[i].name;
      const float textTop = cell.top + 8.0f + mIconSize + 5.0f;
      renderTarget->DrawText(name.c_str(), UINT32(name.size()), mFormat,
        D2D1::RectF(cell.left + 4.0f, textTop, cell.right - 4.0f, cell.bottom), mTextBrush);
    }
  }
}


void Tiles::DiscardDeviceResources() {
  SAFERELEASE(mTextBrush);
  SAFERELEASE(mHoverBrush);
}


HRESULT Tiles::ReCreateDeviceResources(ID2D1RenderTarget *renderTarget) {
  if (!renderTarget) {
    return S_OK;
  }
  MakeBrush(renderTarget, mFontColor, &mTextBrush);
  MakeBrush(renderTarget, mHoverColor, &mHoverBrush);
  return S_OK;
}


void Tiles::UpdatePosition(D2D1_RECT_F parentPosition) {
  mArea = parentPosition;
}


bool Tiles::UpdateDWMColor(ARGB, ID2D1RenderTarget *) {
  return false;
}
