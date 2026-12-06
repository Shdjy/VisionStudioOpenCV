#pragma once

#include <QColor>
#include <QIcon>

/**
 * @brief 矢量 UI 图标生成工具类
 * @details 提供符合工业设计规范的高清、抗锯齿矢量图标生成，确保深色主题与高 DPI 显示下的视觉一致性
 */
class IconUtils
{
public:
    /**
     * @brief 创建标准项目/数据导入 (Import) 托盘图标 (向下箭头+U型托盘)
     * @param color 图标前景色 (默认浅灰 #DCDCDC)
     * @param size 渲染基准分辨率 (默认 64px)
     * @return 高清矢量 QIcon
     */
    static QIcon CreateImportIcon(const QColor& color = QColor(220, 220, 220), int size = 64);

    /**
     * @brief 创建标准项目/数据导出 (Export) 托盘图标 (向上箭头+U型托盘)
     * @param color 图标前景色 (默认浅灰 #DCDCDC)
     * @param size 渲染基准分辨率 (默认 64px)
     * @return 高清矢量 QIcon
     */
    static QIcon CreateExportIcon(const QColor& color = QColor(220, 220, 220), int size = 64);

    /**
     * @brief 创建醒目抗锯齿红色 ❌ 删除图标
     * @param color 图标前景色 (默认工业红 #EB3C3C)
     * @param size 渲染基准分辨率 (默认 64px)
     * @return 高清矢量 QIcon
     */
    static QIcon CreateRedCrossIcon(const QColor& color = QColor(235, 60, 60), int size = 64);

    /**
     * @brief 创建一键全选/全部启用图标 (带勾选框)
     * @param color 图标前景色 (默认嫩绿 #4CAF50)
     * @param size 渲染基准分辨率 (默认 64px)
     * @return 高清矢量 QIcon
     */
    static QIcon CreateSelectAllIcon(const QColor& color = QColor(76, 175, 80), int size = 64);

    /**
     * @brief 创建一键取消/全部禁用图标 (空框或带斜杠方框)
     * @param color 图标前景色 (默认浅灰 #B0B0B0)
     * @param size 渲染基准分辨率 (默认 64px)
     * @return 高清矢量 QIcon
     */
    static QIcon CreateDeselectAllIcon(const QColor& color = QColor(176, 176, 176), int size = 64);

    /**
     * @brief 创建现代通用 AI 闪耀星辉 (Sparkle) 图标
     * @param color 图标主体颜色 (默认星耀紫/蓝 #B388FF)
     * @param size 渲染基准分辨率 (默认 64px)
     * @return 高清矢量 QIcon
     */
    static QIcon CreateAiSparkleIcon(const QColor& color = QColor(179, 136, 255), int size = 64);

    /**
     * @brief 创建工业视觉 AI 智能芯片 (AI Chip) 图标
     * @param color 图标主体颜色 (默认科技青 #00E5FF)
     * @param size 渲染基准分辨率 (默认 64px)
     * @return 高清矢量 QIcon
     */
    static QIcon CreateAiChipIcon(const QColor& color = QColor(0, 229, 255), int size = 64);

    /**
     * @brief 创建标准设置齿轮 (Settings Gear) 矢量图标
     * @param color 图标颜色 (默认浅银灰 #CFD8DC)
     * @param size 渲染基准分辨率 (默认 64px)
     * @return 高清矢量 QIcon
     */
    static QIcon CreateSettingsGearIcon(const QColor& color = QColor(207, 216, 220), int size = 64);

    /**
     * @brief 创建工业视觉检测/光学十字靶标 (Inspection Reticle) 图标
     * @param color 图标颜色 (默认暖金黄 #FFA726)
     * @param size 渲染基准分辨率 (默认 64px)
     * @return 高清矢量 QIcon
     */
    static QIcon CreateInspectionReticleIcon(const QColor& color = QColor(255, 167, 38), int size = 64);

    /**
     * @brief 创建图像放大 (Zoom In) 放大镜加号矢量图标
     * @param color 图标前景色
     * @param size 渲染基准分辨率
     * @return 高清矢量 QIcon
     */
    static QIcon CreateZoomInIcon(const QColor& color = QColor(220, 230, 240), int size = 64);

    /**
     * @brief 创建图像缩小 (Zoom Out) 放大镜减号矢量图标
     * @param color 图标前景色
     * @param size 渲染基准分辨率
     * @return 高清矢量 QIcon
     */
    static QIcon CreateZoomOutIcon(const QColor& color = QColor(220, 230, 240), int size = 64);

    /**
     * @brief 创建自适应视口 (Zoom Fit) 取景四角矢量图标
     * @param color 图标前景色
     * @param size 渲染基准分辨率
     * @return 高清矢量 QIcon
     */
    static QIcon CreateZoomFitIcon(const QColor& color = QColor(129, 212, 250), int size = 64);

    /**
     * @brief 创建 1:1 原始像素比例矢量图标
     * @param color 图标前景色
     * @param size 渲染基准分辨率
     * @return 高清矢量 QIcon
     */
    static QIcon CreateZoomOriginalIcon(const QColor& color = QColor(220, 230, 240), int size = 64);

    /**
     * @brief 创建双视口同步联动 (Sync Views) 双向链条矢量图标
     * @param color 图标前景色
     * @param size 渲染基准分辨率
     * @return 高清矢量 QIcon
     */
    static QIcon CreateSyncViewsIcon(const QColor& color = QColor(77, 208, 225), int size = 64);

    /**
     * @brief 创建测线灰度剖面分析 (Line Profile) 矢量图标
     * @param color 图标前景色
     * @param size 渲染基准分辨率
     * @return 高清矢量 QIcon
     */
    static QIcon CreateLineProfileIcon(const QColor& color = QColor(0, 229, 255), int size = 64);
};
