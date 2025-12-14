// MetricCard Component
// Displays a metric with icon, value, unit, and optional trend

import React from 'react';

interface MetricCardProps {
    title: string;
    value: number | string;
    unit: string;
    icon: React.ReactNode;
    trend?: number;
}

export const MetricCard: React.FC<MetricCardProps> = ({
    title,
    value,
    unit,
    icon,
    trend
}) => {
    return (
        <div className="metric-card">
            <div className="header">
                <span className="title">{title}</span>
                <div className="icon-box md primary">
                    {icon}
                </div>
            </div>
            <div className="value-container">
                <span className="value">{value}</span>
                <span className="unit">{unit}</span>
            </div>
            {trend !== undefined && (
                <div className="trend">
                    {trend > 0 ? '↗' : '↘'} {Math.abs(trend).toFixed(1)}% ultima ora
                </div>
            )}
        </div>
    );
};

