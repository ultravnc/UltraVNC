// This file is part of UltraVNC
// https://github.com/ultravnc/UltraVNC
// https://uvnc.com/
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// SPDX-FileCopyrightText: Copyright (C) 2002-2025 UltraVNC Team Members. All Rights Reserved.
// SPDX-FileCopyrightText: Copyright (C) 1999-2002 Vdacc-VNC & eSVNC Projects. All Rights Reserved.
//


#include "RulesListView.h"
#include <CommCtrl.h>
#include "SettingsManager.h"
#include "resource.h"

extern HINSTANCE	hInstResDLL;

namespace {
void RuleText(UINT id, LPCWSTR fallback, wchar_t (&text)[128])
{
	if (!LoadStringW(hInstResDLL, id, text, _countof(text)))
		wcscpy_s(text, fallback);
}

void ShowAction(HWND list, int index, char action, bool insert)
{
	wchar_t text[128];
	switch (action) {
	case '+': RuleText(IDS_SETTINGS_RULE_ACCEPT, L"Allow", text); break;
	case '?': RuleText(IDS_SETTINGS_RULE_QUERY, L"Query", text); break;
	default: RuleText(IDS_SETTINGS_RULE_REJECT, L"Refuse", text); break;
	}
	LVITEMW item = {};
	item.mask = LVIF_TEXT;
	item.iItem = index;
	item.pszText = text;
	SendMessageW(list, insert ? LVM_INSERTITEMW : LVM_SETITEMW, 0, (LPARAM)&item);
}
}

RulesListView::RulesListView()
{

}
RulesListView::~RulesListView()
{

}
void RulesListView::init(HWND hListView)
{
	this->hListView =  hListView;
	const char* delimiter = ":";
	if (hListView) {
		ListView_DeleteAllItems(hListView);

		wchar_t text[128];
		LVCOLUMNW lvCol = {};
		lvCol.mask = LVCF_TEXT | LVCF_WIDTH;
		lvCol.pszText = text;
		lvCol.cx = 100;
		RuleText(IDS_RULE_ACTION, L"Action", text);
		SendMessageW(hListView, LVM_INSERTCOLUMNW, 0, (LPARAM)&lvCol);
		lvCol.cx = 300;
		RuleText(IDS_RULE_COLUMN, L"Rule", text);
		SendMessageW(hListView, LVM_INSERTCOLUMNW, 1, (LPARAM)&lvCol);
		lvCol.cx = 0;
		wcscpy_s(text, L"string");
		SendMessageW(hListView, LVM_INSERTCOLUMNW, 2, (LPARAM)&lvCol);

		index = 0;
		char* authHost = _strdup(settings->getAuthhosts());
		if (authHost) {
			char* context = nullptr;
			char* token = strtok_s(authHost, delimiter, &context);
			while (token != nullptr) {
				ShowAction(hListView, index, token[0], true);
				char restOfString[1024];
				strcpy_s(restOfString, token + 1);
				ListView_SetItemText(hListView, index, 1, const_cast<char*>(restOfString));
				ListView_SetItemText(hListView, index, 2, const_cast<char*>(token));

				index++;
				token = strtok_s(nullptr, delimiter, &context);
			}
			free(authHost);
		}
	}
}

void RulesListView::addItem(char* caption)
{
	ShowAction(hListView, index, caption[0], true);
	char restOfString[1024];
	strcpy_s(restOfString, caption + 1);
	ListView_SetItemText(hListView, index, 1, const_cast<char*>(restOfString));
	ListView_SetItemText(hListView, index, 2, const_cast<char*>(caption));
	index++;
}

void RulesListView::updateItem(int index, char* caption)
{
	ShowAction(hListView, index, caption[0], false);
	char restOfString[1024];
	strcpy_s(restOfString, caption + 1);
	ListView_SetItemText(hListView, index, 1, const_cast<char*>(restOfString));
	ListView_SetItemText(hListView, index, 2, const_cast<char*>(caption));
}

void RulesListView::selectItem(int index)
{
	WPARAM itemIndex = (WPARAM)index;
	ListView_SetItemState(hListView, -1, 0, LVIS_SELECTED);
	SendMessage(hListView, LVM_ENSUREVISIBLE, itemIndex, FALSE);
	ListView_SetItemState(hListView, itemIndex, LVIS_SELECTED, LVIS_SELECTED);
	ListView_SetItemState(hListView, itemIndex, LVIS_FOCUSED, LVIS_FOCUSED);
	SetFocus(hListView);
}

void RulesListView::removeSelectedItem()
{
	int iSelect = ListView_GetNextItem(hListView, -1, LVNI_SELECTED);
	ListView_DeleteItem(hListView, iSelect);

	selectItem(iSelect);
	if (ListView_GetNextItem(hListView, -1, LVNI_SELECTED) == -1) {
		selectItem(iSelect - 1);
	}
	else if (ListView_GetNextItem(hListView, -1, LVNI_SELECTED) == -1) {
		selectItem(iSelect + 1);
	}
	index--;
}

void RulesListView::moveUp()
{
	int si = ListView_GetNextItem(hListView, -1, LVNI_SELECTED);
	// If nothing selected
	if ((si == -1) || (si == 0)) {
		return;
	}
	LVITEM lv1;
	lv1.mask = LVIF_TEXT;
	lv1.iItem = si;
	lv1.iSubItem = 2;
	char accessRule[256];
	lv1.pszText = (char*)&accessRule[0];
	lv1.cchTextMax = 256;
	ListView_GetItem(hListView, &lv1);

	LVITEM lv2;
	lv2.mask = LVIF_TEXT;
	lv2.iItem = si-1;
	lv2.iSubItem = 2;
	char accessRule2[256];
	lv2.pszText = (char*)&accessRule2[0];
	lv2.cchTextMax = 256;
	ListView_GetItem(hListView, &lv2);

	updateItem(si - 1, accessRule);
	updateItem(si, accessRule2);
	selectItem(si - 1);
}

void RulesListView::moveDown()
{
	int si = ListView_GetNextItem(hListView, -1, LVNI_SELECTED);
	// If nothing selected
	if ((si == -1) || (si == ListView_GetItemCount(hListView) - 1)) {
		return;
	}

	LVITEM lv1;
	lv1.mask = LVIF_TEXT;
	lv1.iItem = si;
	lv1.iSubItem = 2;
	char accessRule[256];
	lv1.pszText = (char*)&accessRule[0];
	lv1.cchTextMax = 256;
	ListView_GetItem(hListView, &lv1);

	LVITEM lv2;
	lv2.mask = LVIF_TEXT;
	lv2.iItem = si + 1;
	lv2.iSubItem = 2;
	char accessRule2[256];
	lv2.pszText = (char*)&accessRule2[0];
	lv2.cchTextMax = 256;
	ListView_GetItem(hListView, &lv2);

	updateItem(si, accessRule2);
	updateItem(si + 1, accessRule);
	selectItem(si + 1);
}


INT_PTR CALLBACK dialogProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	RulesListView* _this;
	BOOL bResult;

	bResult = FALSE;
	if (uMsg == WM_INITDIALOG) {
		_this = (RulesListView*)lParam;
		SetWindowLongPtr(hwnd, GWLP_USERDATA, (LONG_PTR)_this);
		//_this->m_ctrlThis.setWindow(hwnd);
		//_this->updateIcon();
	}
	else {
		_this = (RulesListView*)GetWindowLongPtr(hwnd, GWLP_USERDATA);
		if (_this == 0) {
			return FALSE;
		}
	}

	switch (uMsg) {
	case WM_INITDIALOG:
		bResult = _this->onInitDialog(hwnd);
		break;
	case WM_NOTIFY:
		bResult = FALSE;
		break;
	case WM_COMMAND:
		bResult = _this->onCommand(hwnd, LOWORD(wParam), HIWORD(wParam));
		break;
	case WM_CLOSE:
		bResult = FALSE;
		break;
	case WM_DESTROY:
		bResult = FALSE;
		break;
	case WM_DRAWITEM:
		bResult = TRUE;
		break;
	}

	return bResult;
}

bool RulesListView::onInitDialog(HWND hwnd)
{
	if (isEdit) {
		switch (oldrule[0])
		{
		case '-':
			SendDlgItemMessage(hwnd, IDC_DENY,BM_SETCHECK,true,0);
			break;
		case '+':
			SendDlgItemMessage(hwnd, IDC_ALLOW,BM_SETCHECK,true,0);
			break;
		case '?':
			SendDlgItemMessage(hwnd, IDC_QUERY,BM_SETCHECK,true,0);
			break;
			
		}
		char restOfString[1024]{};
		strcpy_s(restOfString, oldrule + 1);
		SetDlgItemText(hwnd, IDC_FIRST_IP, restOfString);
	}
	else {
		SetDlgItemText(hwnd, IDC_FIRST_IP, "");
		wchar_t text[128];
		RuleText(IDS_RULE_ADD, L"UltraVNC Server - Add IPv4 Access Rule", text);
		SetWindowTextW(hwnd, text);
	}
	HICON hIcon = LoadIcon(GetModuleHandle(NULL), MAKEINTRESOURCE(IDI_WINVNC));
	SendMessage(hwnd, WM_SETICON, ICON_BIG, (LPARAM)hIcon);
	SendMessage(hwnd, WM_SETICON, ICON_SMALL, (LPARAM)hIcon);
	return true;
}

void RulesListView::add()
{
	isEdit = false;
	DialogBoxParam(hInstResDLL, MAKEINTRESOURCE(IDD_EDIT_IP_ACESS_CONTROL),
		NULL, (DLGPROC)dialogProc, (LONG_PTR)this);
}
void RulesListView::edit()
{
	int si = ListView_GetNextItem(hListView, -1, LVNI_SELECTED);
	oldindex = si;
	// If nothing selected
	if (si == -1) {
		return;
	}
	LVITEM lv1;
	lv1.mask = LVIF_TEXT;
	lv1.iItem = si;
	lv1.iSubItem = 2;
	char accessRule[256];
	lv1.pszText = (char*)&accessRule[0];
	lv1.cchTextMax = 256;
	ListView_GetItem(hListView, &lv1);

	strcpy_s(oldrule, accessRule);
	isEdit = true;
	DialogBoxParam(hInstResDLL, MAKEINTRESOURCE(IDD_EDIT_IP_ACESS_CONTROL),
		NULL, (DLGPROC)dialogProc, (LONG_PTR)this);
}

void RulesListView::onOkButtonClick(HWND hwnd)
{
	SetDlgItemText(hwnd, IDC_ERROR_TEXT, "");
	char first[256];
	GetDlgItemText(hwnd, IDC_FIRST_IP, first, 25);
	char rule[256]{};

	if (SendMessage(GetDlgItem(hwnd, IDC_ALLOW), BM_GETCHECK, 0, 0) == BST_CHECKED)
		rule[0] = '+';

	else if (SendMessage(GetDlgItem(hwnd, IDC_DENY), BM_GETCHECK, 0, 0) == BST_CHECKED)
		rule[0] = '-';

	else if (SendMessage(GetDlgItem(hwnd, IDC_QUERY), BM_GETCHECK, 0, 0) == BST_CHECKED)
		rule[0] = '?';
	else {
		wchar_t text[128];
		RuleText(IDS_RULE_MISSING, L"No action selected", text);
		SetDlgItemTextW(hwnd, IDC_ERROR_TEXT, text);
		return;
	}

	
	strcat_s(rule, first);

	if (!isValidIPAddress(first)) {
		wchar_t text[128];
		RuleText(IDS_RULE_INVALID, L"IP address is invalid", text);
		SetDlgItemTextW(hwnd, IDC_ERROR_TEXT, text);
		return;
	}

	if (isEdit)
		updateItem(oldindex, rule);
	else
		addItem(rule);
	
	DestroyWindow(hwnd);
}

bool RulesListView::onCommand(HWND hwnd, UINT cID, UINT nID)
{
	if (nID == BN_CLICKED) {
		switch (cID) {
		case IDOK:
			onOkButtonClick(hwnd);
			break;
		case IDCANCEL:
			DestroyWindow(hwnd);
			break;
		}
	}
	return TRUE;
}

bool RulesListView::isValidNumber(const char* str) {
	int len = strlen(str);
	if (len == 0 || len > 3) return false;
	for (int i = 0; i < len; ++i) {
		if (!isdigit(str[i])) return false;
	}
	int num = std::atoi(str);
	if (num < 0 || num > 255) return false;
	if (len > 1 && str[0] == '0') return false;
	return true;
}

bool RulesListView::isValidIPAddress(const char* ip) {
	char ipCopy[20];
	strncpy_s(ipCopy, ip, 19);
	ipCopy[19] = '\0';

	char* context = NULL;
	char* token = strtok_s(ipCopy, ".", &context);
	int count = 0;

	while (token != nullptr) {
		// Check if the token (part between dots) is a valid number
		if (!isValidNumber(token)) {
			return false;
		}

		token = strtok_s(nullptr, ".", &context);
		count++;
	}

	return true;
}

char* RulesListView::getAuthHost()
{
	int itemCount = ListView_GetItemCount(hListView);
	static char result[10000];
	result[0] = '\0';  // Clear buffer for each call
	for (int i = 0; i < itemCount; i++) {
		// Define a LVITEM structure to hold the item's data
		LVITEM lvItem;
		lvItem.iItem = i;           // Specify the item index
		lvItem.iSubItem = 2;        // If you want the first column (subitem)
		lvItem.mask = LVIF_TEXT;    // We want the text

		// Buffer to store the item's text
		char buffer[256];
		lvItem.pszText = buffer;
		lvItem.cchTextMax = sizeof(buffer);
		ListView_GetItem(hListView, &lvItem);
		if (i != 0)
			strcat_s(result, ":");
		strcat_s(result, lvItem.pszText);
	}
	return result;
}



