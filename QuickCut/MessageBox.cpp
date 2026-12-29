#include "MessageBox.h"

#include <algorithm>

#include "Language.h"

#include "Controls/Dialogs.h"



int QuickCut::ShowMessage(LightWinUI3::Window* owner, const std::wstring& text, const std::wstring& title, unsigned int flags)
{
	using namespace LightWinUI3;

	MessageDialog::texts.ok = Tr(L"OK");
	MessageDialog::texts.cancel = Tr(L"Cancel");
	MessageDialog::texts.abort = Tr(L"Abort");
	MessageDialog::texts.retry = Tr(L"Retry");
	MessageDialog::texts.ignore = Tr(L"Ignore");
	MessageDialog::texts.yes = Tr(L"Yes");
	MessageDialog::texts.no = Tr(L"No");

	MessageButtons buttons = MessageButtons::OK;
	switch (flags & MB_TYPEMASK)
	{
		case MB_OKCANCEL: buttons = MessageButtons::OKCancel; break;
		case MB_ABORTRETRYIGNORE: buttons = MessageButtons::AbortRetryIgnore; break;
		case MB_YESNOCANCEL: buttons = MessageButtons::YesNoCancel; break;
		case MB_YESNO: buttons = MessageButtons::YesNo; break;
		case MB_RETRYCANCEL: buttons = MessageButtons::RetryCancel; break;
		default: buttons = MessageButtons::OK; break;
	}

	MessageIcon icon = MessageIcon::None;
	switch (flags & MB_ICONMASK)
	{
		case MB_ICONHAND: icon = MessageIcon::Error; break;
		case MB_ICONQUESTION: icon = MessageIcon::Question; break;
		case MB_ICONEXCLAMATION: icon = MessageIcon::Warning; break;
		case MB_ICONASTERISK: icon = MessageIcon::Information; break;
		default: icon = MessageIcon::None; break;
	}

	/* The second or third button can be the one for Enter. */
	static const DialogResult okCancel[] = { DialogResult::OK, DialogResult::Cancel };
	static const DialogResult yesNo[] = { DialogResult::Yes, DialogResult::No };
	static const DialogResult yesNoCancel[] = { DialogResult::Yes, DialogResult::No, DialogResult::Cancel };
	static const DialogResult retryCancel[] = { DialogResult::Retry, DialogResult::Cancel };
	static const DialogResult abortRetryIgnore[] = { DialogResult::Abort, DialogResult::Retry, DialogResult::Ignore };
	const DialogResult* order = okCancel;
	int count = 1;
	switch (buttons)
	{
		case MessageButtons::OKCancel: order = okCancel; count = 2; break;
		case MessageButtons::YesNo: order = yesNo; count = 2; break;
		case MessageButtons::YesNoCancel: order = yesNoCancel; count = 3; break;
		case MessageButtons::RetryCancel: order = retryCancel; count = 2; break;
		case MessageButtons::AbortRetryIgnore: order = abortRetryIgnore; count = 3; break;
		default: break;
	}
	int defaultIndex = (flags & MB_DEFBUTTON2) ? 1 : (flags & MB_DEFBUTTON3) ? 2 : 0;
	defaultIndex = std::max(0, std::min(count - 1, defaultIndex));
	DialogResult defaultResult = order[defaultIndex];

	DialogResult answer = MessageDialog::Show(owner, text, title, buttons, icon, defaultResult);
	switch (answer)
	{
		case DialogResult::OK: return IDOK;
		case DialogResult::Cancel: return IDCANCEL;
		case DialogResult::Yes: return IDYES;
		case DialogResult::No: return IDNO;
		case DialogResult::Abort: return IDABORT;
		case DialogResult::Retry: return IDRETRY;
		case DialogResult::Ignore: return IDIGNORE;
		default: return IDCANCEL;
	}
}
