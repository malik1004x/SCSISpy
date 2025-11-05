// SCSISpy.cpp : Defines the entry point for the application.
//

#include "framework.h"
#include "SCSISpy.h"
#include<CommCtrl.h>
#include<winioctl.h>

#include "iocode.h"

#define MAX_LOADSTRING 100
#define WM_APP_CDB_RECEIVED (WM_APP + 12)
#define IDC_CHECKBOX_ENABLE 1025

typedef struct _CDB_DATA {
    wchar_t timestamp[32];
    wchar_t cdbString[64];
    wchar_t detailsString[128];
} CDB_DATA, * PCDB_DATA;

typedef struct _SCSI_OPCODE {
    UCHAR code;
    WCHAR desc[128];
} SCSI_OPCODE;

SCSI_OPCODE opcodes[] = {
{0x00, L"TEST UNIT READY"},
{0x03, L"REQUEST SENSE"},
{0x12, L"INQUIRY"},
{0x1A, L"MODE SENSE (6)"},
{0x1B, L"START STOP UNIT / LOAD UNLOAD"},
{0x1E, L"PREVENT ALLOW MEDIUM REMOVAL"},
{0x23, L"READ FORMAT CAPACITIES"},
{0x25, L"READ CAPACITY (10)"},
{0x28, L"READ (10)"},
{0x2A, L"WRITE (10)"},
{0x2B, L"SEEK (10)"},
{0x35, L"SYNCHRONIZE CACHE (10)"},
{0x3B, L"WRITE BUFFER"},
{0x3C, L"READ BUFFER"},
{0x42, L"READ SUB-CHANNEL"},
{0x43, L"READ TOC / PMA / ATIP"},
{0x46, L"GET CONFIGURATION"},
{0x4A, L"GET EVENT STATUS NOTIFICATION"},
{0x51, L"READ DISC INFORMATION"},
{0x52, L"READ TRACK INFORMATION"},
{0x5A, L"MODE SENSE (10)"},
{0x5C, L"READ BUFFER CAPACITY"},
{0xA8, L"READ (12)"},
{0xAD, L"READ DVD STRUCTURE"},
{0xB6, L"READ (CD)"},
{0xBE, L"READ CD MSF"}
};


// Global Variables:
HINSTANCE hInst;                                // current instance
HWND hWndListView;
WCHAR szTitle[MAX_LOADSTRING];                  // The title bar text
WCHAR szWindowClass[MAX_LOADSTRING];            // the main window class name
volatile BOOL enabled = TRUE;

// Forward declarations of functions included in this code module:
ATOM                MyRegisterClass(HINSTANCE hInstance);
BOOL                InitInstance(HINSTANCE, int);
LRESULT CALLBACK    WndProc(HWND, UINT, WPARAM, LPARAM);
INT_PTR CALLBACK    About(HWND, UINT, WPARAM, LPARAM);

int APIENTRY wWinMain(_In_ HINSTANCE hInstance,
                     _In_opt_ HINSTANCE hPrevInstance,
                     _In_ LPWSTR    lpCmdLine,
                     _In_ int       nCmdShow)
{
    UNREFERENCED_PARAMETER(hPrevInstance);
    UNREFERENCED_PARAMETER(lpCmdLine);

    // TODO: Place code here.

    // Initialize global strings
    LoadStringW(hInstance, IDS_APP_TITLE, szTitle, MAX_LOADSTRING);
    LoadStringW(hInstance, IDC_SCSISPY, szWindowClass, MAX_LOADSTRING);
    MyRegisterClass(hInstance);

    // Perform application initialization:
    if (!InitInstance (hInstance, nCmdShow))
    {
        return FALSE;
    }

    HACCEL hAccelTable = LoadAccelerators(hInstance, MAKEINTRESOURCE(IDC_SCSISPY));

    MSG msg;

    // Main message loop:
    while (GetMessage(&msg, nullptr, 0, 0))
    {
        if (!TranslateAccelerator(msg.hwnd, hAccelTable, &msg))
        {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
    }

    return (int) msg.wParam;
}



//
//  FUNCTION: MyRegisterClass()
//
//  PURPOSE: Registers the window class.
//
ATOM MyRegisterClass(HINSTANCE hInstance)
{
    WNDCLASSEXW wcex;

    wcex.cbSize = sizeof(WNDCLASSEX);

    wcex.style          = CS_HREDRAW | CS_VREDRAW;
    wcex.lpfnWndProc    = WndProc;
    wcex.cbClsExtra     = 0;
    wcex.cbWndExtra     = 0;
    wcex.hInstance      = hInstance;
    wcex.hIcon          = LoadIcon(hInstance, MAKEINTRESOURCE(IDI_SCSISPY));
    wcex.hCursor        = LoadCursor(nullptr, IDC_ARROW);
    wcex.hbrBackground  = (HBRUSH)(COLOR_WINDOW+1);
    wcex.lpszMenuName   = MAKEINTRESOURCEW(IDC_SCSISPY);
    wcex.lpszClassName  = szWindowClass;
    wcex.hIconSm        = LoadIcon(wcex.hInstance, MAKEINTRESOURCE(IDI_SMALL));

    return RegisterClassExW(&wcex);
}

//
//   FUNCTION: InitInstance(HINSTANCE, int)
//
//   PURPOSE: Saves instance handle and creates main window
//
//   COMMENTS:
//
//        In this function, we save the instance handle in a global variable and
//        create and display the main program window.
//
BOOL InitInstance(HINSTANCE hInstance, int nCmdShow)
{
   hInst = hInstance; // Store instance handle in our global variable

   HWND hWnd = CreateWindowW(szWindowClass, szTitle, WS_OVERLAPPEDWINDOW,
      CW_USEDEFAULT, 0, CW_USEDEFAULT, 0, nullptr, nullptr, hInstance, nullptr);

   if (!hWnd)
   {
      return FALSE;
   }

   ShowWindow(hWnd, nCmdShow);
   UpdateWindow(hWnd);

   return TRUE;
}

void InitListViewColumns(HWND hWndListView) {
    LVCOLUMN lvc;
    lvc.mask = LVCF_FMT | LVCF_WIDTH | LVCF_TEXT | LVCF_SUBITEM;

    lvc.iSubItem = 0;
    lvc.pszText = (LPWSTR)L"Timestamp";
    lvc.cx = 150;
    lvc.fmt = LVCFMT_LEFT;
    ListView_InsertColumn(hWndListView, 0, &lvc);

    lvc.iSubItem = 1;
    lvc.pszText = (LPWSTR)L"Command (CDB)";
    lvc.cx = 250;
    ListView_InsertColumn(hWndListView, 1, &lvc);

    lvc.iSubItem = 2;
    lvc.pszText = (LPWSTR)L"Details";
    lvc.cx = 300;
    ListView_InsertColumn(hWndListView, 2, &lvc);
}

DWORD WINAPI MyWorkerThread(LPVOID lpParameter) {
    HWND hMainWnd = (HWND)lpParameter;
    HANDLE hDevice = CreateFileW(L"\\\\.\\SCSISpy", GENERIC_READ | GENERIC_WRITE,
        0, NULL, OPEN_EXISTING, 0, NULL);

    if (hDevice == INVALID_HANDLE_VALUE) {
        if(MessageBoxA(hMainWnd, "ale zainstaluj moze driver najpierw xd", "debil moment", MB_OK | MB_ICONERROR)) exit(1);
    }

    while (TRUE) {
        if (enabled) {
            CDB_DATA* pData = (CDB_DATA*)malloc(sizeof(CDB_DATA));
            if (!pData) {
                Sleep(1000);
                continue;
            }

            UCHAR cdbBuffer[16];
            DWORD bytesReturned = 0;

            DeviceIoControl(
                hDevice,
                IOCTL_SCSISPY_GETCDB,
                NULL,
                0,
                cdbBuffer, 
                16,
                &bytesReturned,
                NULL
            );

            if (bytesReturned > 0) {
                SYSTEMTIME st;
                GetLocalTime(&st);
                swprintf_s(pData->timestamp, 32, L"%02d:%02d:%02d.%03d",
                    st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);

                wchar_t* tempPtr = pData->cdbString;
                for (DWORD i = 0; i < bytesReturned; ++i) {
                    int written = swprintf_s(tempPtr, 4, L"%02X ", cdbBuffer[i]);
                    if (written > 0) {
                        tempPtr += written;
                    }
                }

                BOOL found = FALSE;

                for (int i = 0; i < sizeof(opcodes) / sizeof(*opcodes); i++) {
                    if (opcodes[i].code == cdbBuffer[0]) {
                        swprintf_s(pData->detailsString, 128, opcodes[i].desc);
                        found = TRUE;
                    }
                }

                if(!found) swprintf_s(pData->detailsString, 128, L"jakis dziwny kod: 0x%02X", cdbBuffer[0]);



                PostMessageW(hMainWnd, WM_APP_CDB_RECEIVED, 0, (LPARAM)pData);
            }
            else {
                free(pData);
            }
        }


        Sleep(250);
    }

    CloseHandle(hDevice);
    return 0;
}

//
//  FUNCTION: WndProc(HWND, UINT, WPARAM, LPARAM)
//
//  PURPOSE: Processes messages for the main window.
//
//  WM_COMMAND  - process the application menu
//  WM_PAINT    - Paint the main window
//  WM_DESTROY  - post a quit message and return
//
//
LRESULT CALLBACK WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    switch (message)
    {
    case WM_CREATE:
    {
        RECT rcClient;
        GetClientRect(hWnd, &rcClient);

        HWND hWndCheckbox = CreateWindowEx(
            0,
            L"BUTTON",
            L"odpalone?",
            WS_TABSTOP | WS_VISIBLE | WS_CHILD | BS_AUTOCHECKBOX,
            0,0, 200, 20, // x, y, width, height
            hWnd, // Parent window
            (HMENU)IDC_CHECKBOX_ENABLE,
            (HINSTANCE)GetWindowLongPtr(hWnd, GWLP_HINSTANCE),
            NULL
        );

        CheckDlgButton(hWnd, IDC_CHECKBOX_ENABLE, BST_CHECKED);


        hWndListView = CreateWindowEx(
            0L,
            WC_LISTVIEW,              
            L"",        
            WS_CHILD | LVS_REPORT | WS_VISIBLE,
            0, 20,
            rcClient.right - rcClient.left,
            rcClient.bottom - rcClient.top -20,
            hWnd,
            (HMENU)100,       
            hInst,               
            NULL
        );
        InitListViewColumns(hWndListView);

        HANDLE hThread;
        DWORD dwThreadId;

        hThread = CreateThread(
            NULL,  
            0, 
            MyWorkerThread,
            (LPVOID)hWnd,
            0,    
            &dwThreadId   
        );

        if (hThread == NULL) {
            MessageBoxA(hWnd, "thread sie nie zrobil wtf", "error xd", MB_OK | MB_ICONERROR);
        }
        else {
            CloseHandle(hThread);
        }
        break;
    }
    case WM_APP_CDB_RECEIVED:
    {

        CDB_DATA* pData = (CDB_DATA*)lParam;
        if (pData == NULL) {
            MessageBoxA(hWnd, "otrzymano puste pData jakos idk", "error", MB_OK | MB_ICONASTERISK);
            break;
        }

        LVITEM lvi = { 0 };
        lvi.mask = LVIF_TEXT;
        lvi.iItem = 0;
        lvi.iSubItem = 0;
        lvi.pszText = pData->timestamp;

        int itemIndex = ListView_InsertItem(hWndListView, &lvi);

        if (itemIndex != -1) {
            ListView_SetItemText(hWndListView, itemIndex, 1, pData->cdbString);
            ListView_SetItemText(hWndListView, itemIndex, 2, pData->detailsString);
        }

        free(pData);
        break;
    }
    case WM_COMMAND:
        {
            int wmId = LOWORD(wParam);
            // Parse the menu selections:
            switch (wmId)
            {
            case IDM_ABOUT:
                DialogBox(hInst, MAKEINTRESOURCE(IDD_ABOUTBOX), hWnd, About);
                break;
            case IDM_EXIT:
                DestroyWindow(hWnd);
                break;
            case IDC_CHECKBOX_ENABLE:
                if (HIWORD(wParam) == BN_CLICKED) {
                    enabled = (IsDlgButtonChecked(hWnd, IDC_CHECKBOX_ENABLE) == BST_CHECKED);
                }
                break;
            default:
                return DefWindowProc(hWnd, message, wParam, lParam);
            }
        }
        break;
    case WM_PAINT:
        {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hWnd, &ps);
            // TODO: Add any drawing code that uses hdc here...
            EndPaint(hWnd, &ps);
        }
        break;
    case WM_DESTROY:
        PostQuitMessage(0);
        break;
    default:
        return DefWindowProc(hWnd, message, wParam, lParam);
    }
    return 0;
}

// Message handler for about box.
INT_PTR CALLBACK About(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam)
{
    UNREFERENCED_PARAMETER(lParam);
    switch (message)
    {
    case WM_INITDIALOG:
        return (INT_PTR)TRUE;

    case WM_COMMAND:
        if (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL)
        {
            EndDialog(hDlg, LOWORD(wParam));
            return (INT_PTR)TRUE;
        }
        break;
    }
    return (INT_PTR)FALSE;
}
