#pragma once

#include <QMainWindow>
#include <QDockWidget>
#include <QElapsedTimer>
#include <QLabel>
#include <QSplitter>
#include <opencv2/opencv.hpp>
#include "../bll/FlowGraph.h"
#include "../bll/PipelineManager.h"
#include "../detection/DetectionTaskManager.h"
#include "ImageViewer.h"
#include "OperatorTreeWidget.h"
#include "FlowGraphWidget.h"
#include "NodePropertyDialog.h"
#include "PipelineListWidget.h"
#include "PropertyPanel.h"
#include "CodePreviewWidget.h"
#include "LogPanelWidget.h"
#include "HistogramWidget.h"
#include "detection/DetectionPanelWidget.h"
#include "ai/AiAssistantWidget.h"

namespace Ui {
class MainWindow;
}

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

protected:
    void showEvent(QShowEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private slots:
    void OnOpenImage();
    void OnSaveImage();
    void OnImportProject();
    void OnExportProject();
    void OnRunPipeline();
    void OnClearPipeline();
    void OnAbout();
    void OnResetLayout();

    void OnToggleCodeDock();
    void OnToggleLogDock();
    void OnToggleDetectionDock();
    void OnToggleAiDock();
    void OnShowBatchTestDialog();

    void OnOperatorAddRequested(const QString& opName);
    void OnStepSelected(int index);
    void OnFlowNodeSelected(const QString& nodeId);
    void OnFlowNodeEditRequested(const QString& nodeId);
    void OnPipelineExecutionCompleted(double totalTimeMs);
    void OnCreateMaskDialog();
    void OnShowAiSettingsDialog();
    void OnDetectionResultRendered(const cv::Mat& visualization);

private:
    Ui::MainWindow* ui;

    // 业务与调度核心
    PipelineManager _pipelineManager;
    FlowGraph _flowGraph;
    DetectionTaskManager _taskManager;
    cv::Mat _openedSourceImage;
    cv::Mat _currentSourceImage;

    // 界面核心组件
    ImageViewer* _imageViewer = nullptr;
    OperatorTreeWidget* _operatorTree = nullptr;
    FlowGraphWidget* _flowGraphWidget = nullptr;
    PipelineListWidget* _pipelineList = nullptr;
    NodePropertyDialog* _nodeParamDialog = nullptr;
    PropertyPanel* _propertyPanel = nullptr;
    CodePreviewWidget* _codePreview = nullptr;
    LogPanelWidget* _logPanel = nullptr;
    HistogramWidget* _histogramWidget = nullptr;
    DetectionPanelWidget* _detectionPanel = nullptr;
    AiAssistantWidget* _aiAssistant = nullptr;

    // 中央三栏核心容器（中：算法流程图 | 右上：图像显示 | 右下：按需显示直方图与剖面）
    QSplitter* _centerSplitter = nullptr;
    QSplitter* _rightViewSplitter = nullptr;

    // 停靠窗口（最左侧算子库占比最小；质检/AI/代码/日志按需弹出）
    QDockWidget* _dockOperators = nullptr;
    QDockWidget* _dockCode = nullptr;
    QDockWidget* _dockLog = nullptr;
    QDockWidget* _dockDetection = nullptr;
    QDockWidget* _dockAi = nullptr;

    // 状态栏标签
    QLabel* _lblStatusInfo = nullptr;
    QLabel* _lblPipelineTime = nullptr;
    QLabel* _lblImageDim = nullptr;

    bool _isFirstShow = true;
    bool _preserveSourceViewAfterRoiEdit = false;
    QElapsedTimer _operatorDockShrinkTimer;
    bool _isAutoExpandingOperatorDock = false;

    void InitUiAndDocks();
    void SetupConnections();
    void LoadDefaultTestImage();
    void SyncSelectedNodeRoisToViewer(const QString& nodeId);
    void SyncEffectiveSourceImage(const cv::Mat& img, const QString& labelSuffix = "");
};
