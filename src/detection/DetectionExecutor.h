#pragma once

#include "DetectionTask.h"
#include "InspectionRuleEngine.h"
#include "ObjectCounter.h"
#include "DefectDetector.h"
#include "GeometryMeasurement.h"
#include "../bll/FlowGraph.h"
#include <opencv2/opencv.hpp>
#include <string>

/**
 * @brief 检测任务执行与调度器 (DetectionExecutor)
 *
 * 协调执行流程图质检验证、调用业务规则判定引擎、并在最终输出图上叠加 OK/NG 判定水印。
 */
class DetectionExecutor
{
public:
    /**
     * @brief 基于手动编辑的 DAG 算法流程图执行质检验证 (主推荐路径)
     * @param input 输入待检工件图像
     * @param flowGraph 手动编辑的 DAG 算法流程图
     * @param optionalTaskRules 可选质检方案规则（当流程图无内置判定节点时作为兜底公差规则）
     * @param outResult 输出汇总检测数据与可视化叠加图
     * @param outDecision 输出最终 OK/NG 业务判定决策
     * @param errorMsg 错误信息输出
     * @return 成功返回 true，流程图为空或异常返回 false
     */
    static bool ExecuteFlowGraph(
        const cv::Mat& input,
        const FlowGraph& flowGraph,
        const DetectionTask* optionalTaskRules,
        DetectionResult& outResult,
        InspectionDecision& outDecision,
        std::string& errorMsg);

    /**
     * @brief 兼容执行指定的独立检测任务模板 (供单元测试或旧任务兼容)
     * @param input 输入待检工件图像
     * @param task 检测任务定义
     * @param outResult 输出检测数据与叠加图
     * @param outDecision 输出业务判定决策
     * @param errorMsg 错误输出
     * @return 成功返回 true，算法异常返回 false
     */
    static bool ExecuteTask(
        const cv::Mat& input,
        const DetectionTask& task,
        DetectionResult& outResult,
        InspectionDecision& outDecision,
        std::string& errorMsg);

private:
    static void OverlayVerdictBadge(cv::Mat& canvas, const InspectionDecision& decision);
};
