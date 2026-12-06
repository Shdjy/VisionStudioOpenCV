#pragma once

#include <QTimer>
#include <QWidget>
#include "../bll/FlowGraph.h"
#include "../bll/PipelineManager.h"
#include "../core/RoiModel.h"

namespace Ui {
class PropertyPanel;
}

class PropertyPanel : public QWidget
{
    Q_OBJECT

public:
    explicit PropertyPanel(QWidget* parent = nullptr);
    ~PropertyPanel() override;

    void SetPipelineManager(PipelineManager* pipelineMgr);

    /**
     * @brief 绑定当前 DAG 流程图管理器
     * @param flowGraph FlowGraph 指针
     */
    void SetFlowGraph(FlowGraph* flowGraph);

    /**
     * @brief 设置当前生效的主图像源（用于基准示教功能）
     * @param sourceImg 标准基准图
     */
    void SetSourceImage(const cv::Mat& sourceImg);

    /**
     * @brief 设置底图输入源（主界面打开的图，供流程调度回退使用）
     * @param baseImg 主界面打开的原图
     */
    void SetBaseSourceImage(const cv::Mat& baseImg);

    /**
     * @brief 设置中文算法原理与教学指导区域的显隐状态
     * @param visible true 为展开显示，false 为折叠隐藏（默认隐藏以释放参数调节空间）
     */
    void SetPrincipleDocVisible(bool visible);

    /**
     * @brief 判断当前是否处于展开显示算法原理的状态
     * @return true 表示原理区域可见
     */
    bool IsPrincipleDocVisible() const;

public slots:
    void SetCurrentStep(int stepIndex);

    /**
     * @brief 选中流程图节点并构建参数、ROI、示教与结果面板
     * @param nodeId 节点 ID
     */
    void SetCurrentNode(const QString& nodeId);

    void ShowOperatorPreview(const QString& opName);

signals:
    void ParameterChanged(int stepIndex);
    void NodeParameterChanged(const QString& nodeId);
    void StartDrawRoiRequested(RoiRole role, RoiShapeType shape);
    void FocusRoiInSourceViewRequested(const QString& nodeId);
    void NodeRoisChanged(const QString& nodeId);
    void NodeTeachTriggered(const QString& nodeId);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    Ui::PropertyPanel* ui;
    PipelineManager* _pipelineMgr = nullptr;
    FlowGraph* _flowGraph = nullptr;
    cv::Mat _sourceImage;
    cv::Mat _baseSourceImage;

    int _currentStepIndex = -1;
    QString _currentNodeId;
    bool _isPreviewMode = false;
    std::unique_ptr<IFlowNode> _previewFlowNode;

    QTimer* _executionDebounceTimer = nullptr;
    int _pendingStepIndex = -1;
    QString _pendingNodeId;

    void ClearDynamicWidgets();
    void UpdatePrincipleDocButtonState(bool hasDoc);
    void BuildParamControlsFromList(
        std::vector<OpParameter>& params,
        bool isPreview,
        const std::function<void(const std::string&, const std::variant<int, double, bool, std::string>&)>& onParamChanged);
    void BuildRoiAndTeachSection(FlowGraphNode* gNode);
    void BuildResultsSummarySection(const FlowGraphNode* gNode);
    void ScheduleExecution(int stepIndex);
    void ScheduleFlowExecution(const QString& nodeId);
};
