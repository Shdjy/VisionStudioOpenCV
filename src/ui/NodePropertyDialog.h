#pragma once

#include "PropertyPanel.h"
#include <QDialog>
#include <QString>

/**
 * @brief 流程图节点参数与 ROI 独立浮动编辑窗口
 *
 * 替代原有的固定停靠窗口，仅在用户在流程图中右键（或双击）节点时弹出，
 * 采用非模态浮动设计以保证用户可同时在主视口交互绘制/调整 ROI。
 */
class NodePropertyDialog : public QDialog
{
    Q_OBJECT

public:
    explicit NodePropertyDialog(QWidget* parent = nullptr);
    ~NodePropertyDialog() override = default;

    /**
     * @brief 获取内嵌的属性与 ROI 编辑面板指针
     * @return PropertyPanel 指针
     */
    PropertyPanel* GetPropertyPanel() const { return _propertyPanel; }

    /**
     * @brief 设置弹窗默认锚定参考控件（例如中间流程图区域，避免遮挡右侧图像视口）
     * @param regionWidget 目标参考控件指针
     */
    void SetAnchorRegionWidget(QWidget* regionWidget) { _anchorRegionWidget = regionWidget; }

    /**
     * @brief 打开或刷新指定节点的参数编辑窗口
     * @param nodeId 流程图节点 ID
     * @param nodeDisplayTitle 节点展示名称
     */
    void OpenForNode(const QString& nodeId, const QString& nodeDisplayTitle);

signals:
    void RunFlowRequested();

private:
    PropertyPanel* _propertyPanel = nullptr;
    QWidget* _anchorRegionWidget = nullptr;
    bool _hasPositioned = false;
};
