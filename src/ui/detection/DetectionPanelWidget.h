#pragma once

#include <QWidget>
#include <opencv2/opencv.hpp>
#include "../../bll/FlowGraph.h"
#include "../../detection/DetectionTaskManager.h"
#include "../../detection/DetectionExecutor.h"

namespace Ui {
class DetectionPanelWidget;
}

/**
 * @brief 流程驱动的智能检测与质检驾驶舱面板 (UI 表现层)
 *
 * 直接执行并验证用户手动编辑的 DAG 算法流程图，汇总各 ROI/检测/逻辑节点的 OK/NG 判定与明细。
 */
class DetectionPanelWidget : public QWidget
{
    Q_OBJECT

public:
    explicit DetectionPanelWidget(
        DetectionTaskManager* taskManager,
        QWidget* parent = nullptr);
    ~DetectionPanelWidget() override;

    /**
     * @brief 绑定当前待验证的 DAG 算法流程图
     * @param flowGraph FlowGraph 指针
     */
    void SetFlowGraph(FlowGraph* flowGraph);

    /**
     * @brief 设置当前主图像源
     */
    void SetSourceImage(const cv::Mat& img);

    /**
     * @brief 执行当前手动编辑的算法流程质检验证
     */
    void RunCurrentDetection();

    /**
     * @brief 刷新显示当前绑定流程图的节点与连线概要信息
     */
    void RefreshFlowStatus();

signals:
    void DetectionExecuted(const cv::Mat& visualization);
    void BatchTestRequested();

private slots:
    void OnTaskSelectionChanged(int index);
    void OnNewCountTaskClicked();
    void OnNewDefectTaskClicked();
    void OnDeleteTaskClicked();
    void OnRunClicked();
    void OnBatchTestClicked();
    void OnTaskListChanged();

private:
    Ui::DetectionPanelWidget* ui;
    DetectionTaskManager* _taskManager = nullptr;
    FlowGraph* _flowGraph = nullptr;
    cv::Mat _sourceImage;

    void RefreshTaskComboBox();
    void LoadTaskToUi(const DetectionTask* task);
    void SaveUiToTask(DetectionTask* task);
    void DisplayResult(const DetectionResult& result, const InspectionDecision& decision);
};
