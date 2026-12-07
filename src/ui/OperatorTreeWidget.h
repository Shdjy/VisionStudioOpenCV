#pragma once

#include <QPoint>
#include <QSize>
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

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;
    int GetRecommendedWidth() const;
    void PopulateOperators();

signals:
    void OperatorSelected(const QString& opName);
    void OperatorAddRequested(const QString& opName);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private slots:
    void OnSearchTextChanged(const QString& text);
    void OnItemDoubleClicked(QTreeWidgetItem* item, int column);

private:
    Ui::OperatorTreeWidget* ui;
    QPoint _dragStartPos;
    int _recommendedWidth = 220;
    void BuildCategoryTree(const std::vector<FlowNodeMeta>& ops);
    void UpdateRecommendedWidth();
};
