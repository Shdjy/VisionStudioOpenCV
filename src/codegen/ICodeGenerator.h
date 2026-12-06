#pragma once

#include "../bll/FlowGraph.h"
#include "../bll/PipelineManager.h"
#include <string>

/**
 * @brief 代码生成器抽象接口
 */
class ICodeGenerator
{
public:
    virtual ~ICodeGenerator() = default;

    /**
     * @brief 基于传统多分支流水线生成可运行代码
     * @param pipeline 流水线管理器
     * @param inputImagePath 输入测试图像路径
     * @return 源码字符串
     */
    virtual std::string Generate(const PipelineManager& pipeline, const std::string& inputImagePath = "test.jpg") const = 0;

    /**
     * @brief 基于 DAG 算法流程图拓扑排序生成完整代码 (含位置修正与 NG 分支)
     * @param flowGraph DAG 流程图
     * @param inputImagePath 输入测试图像路径
     * @return 源码字符串
     */
    virtual std::string GenerateFlow(const FlowGraph& flowGraph, const std::string& inputImagePath = "test.jpg") const = 0;

    /**
     * @brief 获取语言名称 (如 "C++ (OpenCV)", "Python (cv2)")
     */
    virtual std::string GetLanguageName() const = 0;
};
