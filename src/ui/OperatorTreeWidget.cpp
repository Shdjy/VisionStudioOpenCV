#include "OperatorTreeWidget.h"
#include "ui_OperatorTreeWidget.h"
#include "../core/OpCategory.h"
#include <QApplication>
#include <QDrag>
#include <QMimeData>
#include <QMouseEvent>
#include <QStyle>
#include <map>

namespace
{
QString StripTrailingParen(const std::string& raw)
{
    QString text = QString::fromStdString(raw).trimmed();
    int idx = text.lastIndexOf(" (");
    if (idx > 0 && text.endsWith(')'))
    {
        text = text.left(idx).trimmed();
    }
    return text;
}
} // namespace

OperatorTreeWidget::OperatorTreeWidget(QWidget* parent)
    : QWidget(parent)
    , ui(new Ui::OperatorTreeWidget)
{
    ui->setupUi(this);

    ui->treeOperators->setIndentation(10);
    ui->treeOperators->setExpandsOnDoubleClick(false);
    ui->treeOperators->setDragEnabled(true);
    ui->treeOperators->viewport()->installEventFilter(this);
    ui->treeOperators->setStyleSheet("QTreeWidget::item { padding: 2px 2px; }");

    connect(ui->editSearch, &QLineEdit::textChanged, this, &OperatorTreeWidget::OnSearchTextChanged);
    connect(ui->treeOperators, &QTreeWidget::itemDoubleClicked, this, &OperatorTreeWidget::OnItemDoubleClicked);
    connect(ui->treeOperators, &QTreeWidget::itemClicked, [this](QTreeWidgetItem* item, int column) {
        Q_UNUSED(column);
        if (!item)
        {
            return;
        }
        if (item->childCount() > 0)
        {
            item->setExpanded(!item->isExpanded());
            return;
        }
        QString opName = item->data(0, Qt::UserRole).toString();
        if (!opName.isEmpty())
        {
            emit OperatorSelected(opName);
        }
    });
    connect(ui->treeOperators, &QTreeWidget::currentItemChanged, [this](QTreeWidgetItem* current, QTreeWidgetItem* previous) {
        Q_UNUSED(previous);
        if (current && current->childCount() == 0)
        {
            QString opName = current->data(0, Qt::UserRole).toString();
            if (!opName.isEmpty())
            {
                emit OperatorSelected(opName);
            }
        }
    });

    connect(ui->btnAddOperator, &QToolButton::clicked, this, &OperatorTreeWidget::OnAddButtonClicked);
    connect(ui->btnExpandAll, &QToolButton::clicked, ui->treeOperators, &QTreeWidget::expandAll);
    connect(ui->btnCollapseAll, &QToolButton::clicked, ui->treeOperators, &QTreeWidget::collapseAll);

    PopulateOperators();
}

OperatorTreeWidget::~OperatorTreeWidget()
{
    delete ui;
}

bool OperatorTreeWidget::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == ui->treeOperators->viewport())
    {
        if (event->type() == QEvent::MouseButtonPress)
        {
            auto* me = static_cast<QMouseEvent*>(event);
            if (me->button() == Qt::LeftButton)
            {
                _dragStartPos = me->pos();
            }
        }
        else if (event->type() == QEvent::MouseMove)
        {
            auto* me = static_cast<QMouseEvent*>(event);
            if ((me->buttons() & Qt::LeftButton) &&
                (me->pos() - _dragStartPos).manhattanLength() >= QApplication::startDragDistance())
            {
                QTreeWidgetItem* item = ui->treeOperators->itemAt(_dragStartPos);
                if (item && item->childCount() == 0)
                {
                    QString opName = item->data(0, Qt::UserRole).toString();
                    if (!opName.isEmpty())
                    {
                        auto* mimeData = new QMimeData();
                        mimeData->setData("application/x-visionstudio-operator", opName.toUtf8());
                        mimeData->setText(opName);

                        auto* drag = new QDrag(this);
                        drag->setMimeData(mimeData);
                        drag->exec(Qt::CopyAction);
                        return true;
                    }
                }
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

void OperatorTreeWidget::PopulateOperators()
{
    auto ops = FlowNodeRegistry::Instance().GetAllNodes();
    BuildCategoryTree(ops);
}

void OperatorTreeWidget::BuildCategoryTree(const std::vector<FlowNodeMeta>& ops)
{
    ui->treeOperators->clear();

    std::map<OpCategory, std::vector<FlowNodeMeta>> grouped;
    for (const auto& meta : ops)
    {
        grouped[meta.Category].push_back(meta);
    }

    bool isSearching = !ui->editSearch->text().trimmed().isEmpty();
    auto allCats = OpCategoryUtils::GetAllCategories();
    for (auto cat : allCats)
    {
        auto it = grouped.find(cat);
        if (it == grouped.end() || it->second.empty())
        {
            continue;
        }

        auto* catItem = new QTreeWidgetItem(ui->treeOperators);
        QString compactCat = StripTrailingParen(OpCategoryUtils::ToString(cat));
        catItem->setText(0, QString("%1 (%2)").arg(compactCat).arg(it->second.size()));
        catItem->setToolTip(0, QString::fromStdString(OpCategoryUtils::ToString(cat)));
        catItem->setFlags(catItem->flags() & ~Qt::ItemIsSelectable);

        QFont font = catItem->font(0);
        font.setBold(true);
        catItem->setFont(0, font);

        for (const auto& meta : it->second)
        {
            auto* opItem = new QTreeWidgetItem(catItem);
            opItem->setText(0, StripTrailingParen(meta.DisplayName));
            opItem->setToolTip(0, QString("%1 [%2]\n%3\n（双击自动连接上一节点，拖拽至画布后可手动连线）")
                                      .arg(QString::fromStdString(meta.DisplayName),
                                           QString::fromStdString(meta.TypeName),
                                           QString::fromStdString(meta.Description)));
            opItem->setData(0, Qt::UserRole, QString::fromStdString(meta.TypeName));
        }

        bool expandDefault = isSearching ||
                             cat == OpCategory::RoiAndFixture ||
                             cat == OpCategory::LogicAndJudgment;
        catItem->setExpanded(expandDefault);
    }
}

void OperatorTreeWidget::OnSearchTextChanged(const QString& text)
{
    if (text.trimmed().isEmpty())
    {
        PopulateOperators();
        return;
    }

    auto matchedOps = FlowNodeRegistry::Instance().SearchNodes(text.toStdString());
    BuildCategoryTree(matchedOps);
    ui->treeOperators->expandAll();
}

void OperatorTreeWidget::OnItemDoubleClicked(QTreeWidgetItem* item, int column)
{
    Q_UNUSED(column);
    if (!item || item->childCount() > 0)
    {
        return;
    }

    QString opName = item->data(0, Qt::UserRole).toString();
    if (!opName.isEmpty())
    {
        emit OperatorAddRequested(opName);
    }
}

void OperatorTreeWidget::OnAddButtonClicked()
{
    QTreeWidgetItem* cur = ui->treeOperators->currentItem();
    if (cur && cur->childCount() == 0)
    {
        QString opName = cur->data(0, Qt::UserRole).toString();
        if (!opName.isEmpty())
        {
            emit OperatorAddRequested(opName);
        }
    }
}
