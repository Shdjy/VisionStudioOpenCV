#pragma once

#include <QPoint>
#include <QTreeWidgetItem>
#include <QWidget>
#include "../core/FlowNodeRegistry.h"

namespace Ui {
class OperatorTreeWidget;
}

class OperatorTreeWidget : public QWidget
{
    Q_OBJECT

public:
    explicit OperatorTreeWidget(QWidget* parent = nullptr);
    ~OperatorTreeWidget() override;

    void PopulateOperators();

signals:
    void OperatorSelected(const QString& opName);
    void OperatorAddRequested(const QString& opName);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private slots:
    void OnSearchTextChanged(const QString& text);
    void OnItemDoubleClicked(QTreeWidgetItem* item, int column);
    void OnAddButtonClicked();

private:
    Ui::OperatorTreeWidget* ui;
    QPoint _dragStartPos;
    void BuildCategoryTree(const std::vector<FlowNodeMeta>& ops);
};
