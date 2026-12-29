#include "Editor.h"
#include "EditorParts.h"






/* Several exports one after the other, also of different timelines. */
void QuickCut::EditorPage::QueueExport(const EditorExportRequest& request)
{
	EditorExportRequest unique = request;
	unique.name = EditorParts::FindAvailableExportName(unique, this->GetReservedExportFiles());
	QueuedExport prepared;
	if (PrepareExport(unique, prepared) == false)
		return;

	exportQueue.push_back(std::move(prepared));
	UpdateExportButton();
	ShowExportQueue();
}

std::vector<std::wstring> QuickCut::EditorPage::GetReservedExportFiles() const
{
	std::vector<std::wstring> reserved;
	auto add = [&reserved](const EditorExportRequest& request)
	{
		for (const std::wstring& file : EditorParts::GetExportFiles(request))
			reserved.push_back(file);
	};
	if (exportJob != nullptr)
		add(exportJob->request);
	for (const QueuedExport& entry : exportQueue)
		add(entry.request);
	return reserved;
}

void QuickCut::EditorPage::StartNextExport()
{
	if (exportJob != nullptr || exportQueue.empty())
		return;

	QueuedExport next = std::move(exportQueue.front());
	exportQueue.pop_front();
	isQueueRunning = true;
	UpdateExportButton();
	RunExport(next);
}

/* The number of waiting exports stands behind the name of the button. */
void QuickCut::EditorPage::UpdateExportButton()
{
	exportButton->SetText(exportQueue.empty() ? Tr(L"Export") : Tr(L"Export") + L" (" + std::to_wstring(exportQueue.size()) + L")");
	LayoutTopBar();
	Invalidate();
}

void QuickCut::EditorPage::ShowExportQueue()
{
	if (window == nullptr)
		return;

	Point corner = exportButton->LocalToWindow(Point(exportButton->bounds.width - 290.0f, exportButton->bounds.height + 6.0f));
	OpenToolPopup(corner, [this](EditorToolPopup& popup)
	{
		std::vector<PropertyRow> rows;
		PropertyRow title;
		title.kind = PropertyRowKind::Note;
		title.hint = exportQueue.empty() ? Tr(L"The queue is empty.") : Tr(L"These videos are exported one after the other:");
		rows.push_back(title);
		int number = 0;
		for (const QueuedExport& entry : exportQueue)
		{
			PropertyRow row;
			row.kind = PropertyRowKind::Command;
			row.name = std::to_wstring(number + 1) + L". " + entry.request.name + L"  \u00D7";
			row.hint = Tr(L"A click takes it out of the queue.");
			row.onChosen = [this, &popup, number](int)
			{
				if (number < (int)exportQueue.size())
					exportQueue.erase(std::next(exportQueue.begin(), number));
				UpdateExportButton();
				popup.Refresh();
			};
			rows.push_back(row);
			number++;
		}
		rows.push_back({});
		rows.back().kind = PropertyRowKind::Divider;
		PropertyRow more;
		more.kind = PropertyRowKind::Command;
		more.name = Tr(L"Export this timeline...");
		more.onChosen = [this, &popup](int)
		{
			window->ClosePopup(&popup);
			ShowExportSettingsPopup();
		};
		rows.push_back(more);
		PropertyRow start;
		start.kind = PropertyRowKind::Command;
		start.name = Tr(L"Start the queue");
		start.isEnabled = exportQueue.empty() == false && exportJob == nullptr;
		start.onChosen = [this, &popup](int)
		{
			window->ClosePopup(&popup);
			queueDoneCount = 0;
			StartNextExport();
		};
		rows.push_back(start);
		return rows;
	});
}
