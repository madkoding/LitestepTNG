//-------------------------------------------------------------------------------------------------
// /Core/FileSystemLoader.cpp
// The nModules Project
//
// Loads folders and folder items.
//
// Exports the following functions:
//   - void CancelLoad(UINT64 id)
//   - UINT64 LoadFolder(LoadFolderRequest&, FileSystemLoaderResponseHandler*)
//-------------------------------------------------------------------------------------------------
#include "CoreMessages.h"
#include "FileSystemLoader.h"

#include "../Utilities/Macros.h"
#include "../ModuleKit/LiteStep.h"

#include <CommonControls.h>
#include <shellapi.h>
#include <Shlobj.h>
#include <Shlwapi.h>
#include <atomic>
#include <functional>
#include <memory>
#include <thread>
#include <Thumbcache.h>
#include <unordered_map>
#include <vector>
#include "../Utilities/BitmapAlpha.h"
#include <shobjidl.h>

extern HWND ghWndMsgHandler;

struct RequestData {
  explicit RequestData(FileSystemLoaderResponseHandler *handler)
      : handler(handler),
        abort(std::make_shared<std::atomic<bool>>(false)),
        taskHandle(0) {}

  FileSystemLoaderResponseHandler *handler;
  std::shared_ptr<std::atomic<bool>> abort;
  LiteStep::TaskHandle taskHandle;
};

struct LoadFolderTaskContext {
  LoadFolderRequest request;
  UINT64 requestId;
  std::shared_ptr<std::atomic<bool>> abort;
  HWND hwnd;
  bool executed = false;
};

struct LoadItemTaskContext {
  LoadItemRequest request;
  UINT64 requestId;
  std::shared_ptr<std::atomic<bool>> abort;
  HWND hwnd;
  bool executed = false;
};


static void LoadFolderThread(LoadFolderRequest request, UINT64 requestId, std::atomic<bool> *abort, HWND hwnd);
static void LoadFolderItemThread(LoadItemRequest request, UINT64 requestId, std::atomic<bool> *abort, HWND hwnd);

static void CALLBACK LoadFolderTaskExecute(LPVOID context);
static void CALLBACK LoadFolderTaskComplete(LPVOID context, BOOL cancelled);
static void CALLBACK LoadItemTaskExecute(LPVOID context);
static void CALLBACK LoadItemTaskComplete(LPVOID context, BOOL cancelled);

static UINT64 sNextRequestId = 0;
static std::unordered_map<UINT64, RequestData> sOutstandingRequests;

// Worker threads. Each holds a reference to Core.dll (taken before it starts, dropped with
// FreeLibraryAndExitThread), so its code stays mapped until it has returned even when the
// module is unloaded meanwhile: a thumbnail of a video or a cloud file can take longer than
// a recycle. Started only from the module's thread; workers only decrement.
static volatile LONG sWorkers = 0;
static HANDLE sWorkersIdle = nullptr;

namespace {
  struct WorkerStart {
    std::function<void()> run;
    HMODULE module;
  };

  DWORD WINAPI WorkerThread(LPVOID param) {
    WorkerStart *start = reinterpret_cast<WorkerStart*>(param);
    HMODULE module = start->module;
    start->run();
    delete start;
    if (InterlockedDecrement(&sWorkers) == 0) {
      SetEvent(sWorkersIdle);
    }
    FreeLibraryAndExitThread(module, 0);
  }

  bool StartWorker(std::function<void()> run) {
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, LPCWSTR(&WorkerThread), &module)) {
      return false;
    }
    if (sWorkersIdle == nullptr) {
      sWorkersIdle = CreateEventW(nullptr, TRUE, TRUE, nullptr);
      if (sWorkersIdle == nullptr) {
        FreeLibrary(module);
        return false;
      }
    }
    if (InterlockedIncrement(&sWorkers) == 1) {
      ResetEvent(sWorkersIdle);
    }
    WorkerStart *start = new WorkerStart{ std::move(run), module };
    HANDLE thread = CreateThread(nullptr, 0, WorkerThread, start, 0, nullptr);
    if (thread == nullptr) {
      delete start;
      if (InterlockedDecrement(&sWorkers) == 0) {
        SetEvent(sWorkersIdle);
      }
      FreeLibrary(module);
      return false;
    }
    CloseHandle(thread);
    return true;
  }
}


/// <summary>
/// Called when the module unloads, after its message window is gone: tells every load to
/// stop, forgets the requesters and gives the workers a moment to end.
/// </summary>
void FileSystemLoaderShutdown(DWORD timeoutMs) {
  for (auto &request : sOutstandingRequests) {
    request.second.abort->store(true);
  }
  sOutstandingRequests.clear();
  if (sWorkersIdle != nullptr && WaitForSingleObject(sWorkersIdle, timeoutMs) == WAIT_OBJECT_0) {
    CloseHandle(sWorkersIdle);
    sWorkersIdle = nullptr;
  }
  // Otherwise a worker is still busy; it keeps the module mapped until it ends.
}


/// <summary>
/// Tries to load a preview of the item's content (a picture, a video frame, a document
/// page) the way Explorer does, through IShellItemImageFactory and the system's
/// thumbnail cache. Fails for items that only have an icon, which then take the icon
/// paths below and keep things like the shortcut arrow.
/// </summary>
static HRESULT LoadPreviewUsingImageFactory(LoadThumbnailResponse &response, int iconSize, IShellFolder2 *shellFolder, PCUITEMID_CHILD item) {
  IShellItemImageFactory *factory = nullptr;
  HRESULT hr = SHCreateItemWithParent(nullptr, shellFolder, item, IID_PPV_ARGS(&factory));
  if (SUCCEEDED(hr)) {
    SIZE size = { iconSize, iconSize };
    HBITMAP bitmap = nullptr;
    hr = factory->GetImage(size, SIIGBF_RESIZETOFIT | SIIGBF_THUMBNAILONLY, &bitmap);
    if (SUCCEEDED(hr) && bitmap != nullptr) {
      BitmapAlpha::MakeOpaqueIfMissing(bitmap);
      BITMAP bmp;
      GetObjectW(bitmap, sizeof(BITMAP), &bmp);
      response.thumbnail.bitmap = bitmap;
      response.size.height = (FLOAT)bmp.bmHeight;
      response.size.width = (FLOAT)bmp.bmWidth;
      response.type = LoadThumbnailResponse::Type::HBITMAP;
      hr = S_OK;
    } else if (SUCCEEDED(hr)) {
      hr = E_FAIL;
    }
    factory->Release();
  }
  return hr;
}


/// <summary>
/// Tries to load the icon using IThumbnailProvider.
/// </summary>
static HRESULT LoadIconUsingThumbnailProvider(LoadThumbnailResponse &response, int iconSize, IShellFolder2 *shellFolder, PCUITEMID_CHILD item) {
  IThumbnailProvider *thumbnailProvider;
  const ITEMID_CHILD* itemArray[] = { item };
  HRESULT hr = shellFolder->GetUIObjectOf(nullptr, 1, itemArray, IID_IThumbnailProvider, nullptr,
    reinterpret_cast<LPVOID*>(&thumbnailProvider));
  if (SUCCEEDED(hr)) {
    WTS_ALPHATYPE alphaType;
    hr = thumbnailProvider->GetThumbnail(iconSize, &response.thumbnail.bitmap, &alphaType);
    if (SUCCEEDED(hr)) {
      BITMAP bmp;
      GetObjectW(response.thumbnail.bitmap, sizeof(BITMAP), &bmp);
      response.size.height = (FLOAT)bmp.bmHeight;
      response.size.width = (FLOAT)bmp.bmWidth;
      response.type = LoadThumbnailResponse::Type::HBITMAP;
    }
    thumbnailProvider->Release();
  }
  return hr;
}


/// <summary>
/// Tries to load the icon using IExtractImage.
/// </summary>
static HRESULT LoadIconUsingExtractImage(LoadThumbnailResponse &response, int iconSize, IShellFolder2 *shellFolder, PCUITEMID_CHILD item) {
  IExtractImage *extractImage;
  const ITEMID_CHILD* itemArray[] = { item };
  HRESULT hr = shellFolder->GetUIObjectOf(nullptr, 1, itemArray, IID_IExtractImage, nullptr,
    reinterpret_cast<LPVOID*>(&extractImage));
  if (SUCCEEDED(hr)) {
    WCHAR location[MAX_PATH];
    SIZE size = { iconSize, iconSize };
    DWORD flags = 0;
    DWORD priority = IEIT_PRIORITY_NORMAL;

    hr = extractImage->GetLocation(location, _countof(location), &priority, &size, 0, &flags);

    if (SUCCEEDED(hr)) {
      hr = extractImage->Extract(&response.thumbnail.bitmap);
    }

    if (SUCCEEDED(hr)) {
      response.type = LoadThumbnailResponse::Type::HBITMAP;
    }
    extractImage->Release();
  }
  return hr;
}


/// <summary>
/// Tries to load the icon using IExtractIcon.
/// </summary>
static HRESULT LoadIconUsingExtractIcon(LoadThumbnailResponse &response, int iconSize, IShellFolder2 *shellFolder, PCUITEMID_CHILD item) {
  int iconIndex = 0;
  WCHAR iconFile[MAX_PATH];
  UINT flags;
  IExtractIconW *extractIcon;
  const ITEMID_CHILD* itemArray[] = { item };
  HRESULT hr = shellFolder->GetUIObjectOf(nullptr, 1, itemArray, IID_IExtractIconW, nullptr,
    reinterpret_cast<LPVOID*>(&extractIcon));

  // Get the location of the file containing the appropriate icon, and the index of the icon.
  if (SUCCEEDED(hr)) {
    hr = extractIcon->GetIconLocation(GIL_FORSHELL, iconFile, MAX_PATH, &iconIndex, &flags);

    // Extract the icon.
    if (SUCCEEDED(hr)) {
      if (wcscmp(iconFile, L"*") == 0) { // * always leads to bogus icons (32x32) :/
        IImageList *imageList;
        hr = SHGetImageList(iconSize > 48 ? SHIL_JUMBO : (iconSize > 32 ? SHIL_EXTRALARGE : (iconSize > 16 ? SHIL_LARGE : SHIL_SMALL)),
          IID_IImageList, reinterpret_cast<LPVOID*>(&imageList));
        if (SUCCEEDED(hr)) {
          hr = imageList->GetIcon(iconIndex, ILD_TRANSPARENT, &response.thumbnail.icon);
          imageList->Release();
        }
      } else {
        hr = extractIcon->Extract(iconFile, iconIndex, &response.thumbnail.icon, nullptr,
          MAKELONG(iconSize, 0));
      }
    }

    // If the extraction failed, fall back to a 32x32 icon.
    if (hr == S_FALSE) {
      hr = extractIcon->Extract(iconFile, iconIndex, &response.thumbnail.icon, nullptr,
        MAKELONG(32, 0));
    }

    // Add it as an overlay.
    if (hr == S_OK) {
      response.type = LoadThumbnailResponse::Type::HICON;
    }
    extractIcon->Release();
  }
  return hr;
}


static void LoadThumbnail(LoadThumbnailResponse &response, int iconSize, IShellFolder2 *folder, PCUITEMID_CHILD item) {
  response.size.height = (FLOAT)iconSize;
  response.size.width = (FLOAT)iconSize;
  HRESULT hr = LoadPreviewUsingImageFactory(response, iconSize, folder, item);
  if (hr != S_OK) {
    response.size.height = (FLOAT)iconSize;
    response.size.width = (FLOAT)iconSize;
    hr = LoadIconUsingThumbnailProvider(response, iconSize, folder, item);
  }
  if (hr != S_OK) {
    hr = LoadIconUsingExtractImage(response, iconSize, folder, item);
  }
  if (hr != S_OK) {
    hr = LoadIconUsingExtractIcon(response, iconSize, folder, item);
  }
  if (hr != S_OK) {
    response.thumbnail.icon = LoadIcon(nullptr, IDI_ERROR);
    response.type = LoadThumbnailResponse::Type::HICON;
  }
}


static void LoadFolderItemThread(LoadItemRequest request, UINT64 requestId, std::atomic<bool> *abort, HWND hwnd) {
  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

  LoadItemResponse item;
  item.id = request.id;
  LoadThumbnail(item.thumbnail, request.targetIconWidth, request.folder, request.id);

  if (!abort->load()) {
    SendMessage(hwnd, NCORE_FILE_SYSTEM_ITEM_LOAD_COMPLETE, (WPARAM)requestId, (LPARAM)&item);
  }

  ILFree(item.id);
  if (item.thumbnail.type == LoadThumbnailResponse::Type::HBITMAP) {
    DeleteObject(item.thumbnail.thumbnail.bitmap);
  } else if (item.thumbnail.type == LoadThumbnailResponse::Type::HICON) {
    DestroyIcon(item.thumbnail.thumbnail.icon);
  } else {
    ASSERT(false);
  }

  request.folder->Release();
  CoUninitialize();
}

static void LoadFolderThread(LoadFolderRequest request, UINT64 requestId, std::atomic<bool> *abort, HWND hwnd);
static void LoadFolderItemThread(LoadItemRequest request, UINT64 requestId, std::atomic<bool> *abort, HWND hwnd);

static void CALLBACK LoadFolderTaskExecute(LPVOID context) {
  auto ctx = static_cast<LoadFolderTaskContext*>(context);
  if (!ctx) {
    return;
  }
  ctx->executed = true;
  LoadFolderThread(ctx->request, ctx->requestId, ctx->abort.get(), ctx->hwnd);
  ctx->request.folder = nullptr;
}

static void CALLBACK LoadFolderTaskComplete(LPVOID context, BOOL cancelled) {
  std::unique_ptr<LoadFolderTaskContext> ctx(static_cast<LoadFolderTaskContext*>(context));
  if (!ctx) {
    return;
  }
  if (!ctx->executed && ctx->request.folder) {
    ctx->request.folder->Release();
  }
}

static void CALLBACK LoadItemTaskExecute(LPVOID context) {
  auto ctx = static_cast<LoadItemTaskContext*>(context);
  if (!ctx) {
    return;
  }
  ctx->executed = true;
  LoadFolderItemThread(ctx->request, ctx->requestId, ctx->abort.get(), ctx->hwnd);
  ctx->request.folder = nullptr;
}

static void CALLBACK LoadItemTaskComplete(LPVOID context, BOOL cancelled) {
  std::unique_ptr<LoadItemTaskContext> ctx(static_cast<LoadItemTaskContext*>(context));
  if (!ctx) {
    return;
  }
  if (!ctx->executed && ctx->request.folder) {
    ctx->request.folder->Release();
  }
}



static void LoadFolderThread(LoadFolderRequest request, UINT64 requestId, std::atomic<bool> *abort, HWND hwnd) {
  LoadFolderResponse response;

  CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

  IEnumIDList *enumIdList;
  if (SUCCEEDED(request.folder->EnumObjects(nullptr, SHCONTF_FOLDERS | SHCONTF_NONFOLDERS, &enumIdList))) {
    PITEMID_CHILD idNext = nullptr;
    while (!abort->load() && enumIdList->Next(1, &idNext, nullptr) != S_FALSE) {
      STRRET ret;
      if (SUCCEEDED(request.folder->GetDisplayNameOf(idNext, SHGDN_FORPARSING, &ret))) {
        WCHAR buffer[MAX_PATH];
        StrRetToBufW(&ret, idNext, buffer, _countof(buffer));
        if (request.blackList.count(buffer) == 0) {
          response.items.emplace_back();
          LoadItemResponse &item = response.items.back();
          item.id = idNext;
          LoadThumbnail(item.thumbnail, request.targetIconWidth, request.folder, idNext);
          idNext = nullptr;
        } else {
          CoTaskMemFree(idNext);
          idNext = nullptr;
        }
      }
    }
    enumIdList->Release();
  }

  if (!abort->load()) {
    SendMessage(hwnd, NCORE_FILE_SYSTEM_LOAD_COMPLETE, (WPARAM)requestId, (LPARAM)&response);
  }

  for (LoadItemResponse &item : response.items) {
    CoTaskMemFree(item.id);
    if (item.thumbnail.type == LoadThumbnailResponse::Type::HBITMAP) {
      DeleteObject(item.thumbnail.thumbnail.bitmap);
    } else if (item.thumbnail.type == LoadThumbnailResponse::Type::HICON) {
      DestroyIcon(item.thumbnail.thumbnail.icon);
    } else {
      ASSERT(false);
    }
  }

  request.folder->Release();

  CoUninitialize();
}


/// <summary>
/// Asynchronously loads the contents of a folder.
/// </summary>
EXPORT_CDECL(UINT64) NCore_LoadFolder(LoadFolderRequest &request, FileSystemLoaderResponseHandler *handler) {
  UINT64 requestId = ++sNextRequestId;
  auto requestData = sOutstandingRequests.emplace(
    std::piecewise_construct,
    std::forward_as_tuple(requestId),
    std::forward_as_tuple(handler)).first;

  request.folder->AddRef();

  // The thread holds its own reference to the abort flag: a cancel erases the request (and
  // its reference) while the thread may still be reading the flag.
  std::shared_ptr<std::atomic<bool>> abort = requestData->second.abort;
  HWND window = ghWndMsgHandler;
  StartWorker([request, requestId, abort, window] () {
    LoadFolderThread(request, requestId, abort.get(), window);
  });
  return requestId;
}


/// <summary>
/// Asynchronously loads a folder item.
/// </summary>
EXPORT_CDECL(UINT64) NCore_LoadFolderItem(LoadItemRequest &request, FileSystemLoaderResponseHandler *handler) {
  UINT64 requestId = ++sNextRequestId;
  auto requestData = sOutstandingRequests.emplace(
    std::piecewise_construct,
    std::forward_as_tuple(requestId),
    std::forward_as_tuple(handler)).first;

  request.folder->AddRef();

  std::shared_ptr<std::atomic<bool>> abort = requestData->second.abort;
  HWND window = ghWndMsgHandler;
  StartWorker([request, requestId, abort, window] () {
    LoadFolderItemThread(request, requestId, abort.get(), window);
  });
  return requestId;
}


/// <summary>
/// Cancels an outstanding request.
/// </summary>
EXPORT_CDECL(void) NCore_CancelLoad(UINT64 id) {
  auto request = sOutstandingRequests.find(id);
  if (request == sOutstandingRequests.end()) {
    return;  // already completed
  }
  *request->second.abort = true;
  sOutstandingRequests.erase(request);
}


/// <summary>
/// Called by nCores window procedure when it receives a message from the thread.
/// </summary>
void LoadCompleted(UINT64 id, LPVOID result) {
  auto request = sOutstandingRequests.find(id);
  if (request != sOutstandingRequests.end()) {
    // Done: forgotten before the handler runs (which may start new requests, or be destroyed).
    FileSystemLoaderResponseHandler *handler = request->second.handler;
    sOutstandingRequests.erase(request);
    handler->FolderLoaded(id, (LoadFolderResponse*)result);
  }
}


/// <summary>
/// Called by nCores window procedure when it receives a message from the thread.
/// </summary>
void LoadItemCompleted(UINT64 id, LPVOID result) {
  auto request = sOutstandingRequests.find(id);
  if (request != sOutstandingRequests.end()) {
    FileSystemLoaderResponseHandler *handler = request->second.handler;
    sOutstandingRequests.erase(request);
    handler->ItemLoaded(id, (LoadItemResponse*)result);
  }
}














