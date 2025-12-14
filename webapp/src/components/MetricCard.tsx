// MetricCard Component
// Displays a metric with icon, value, unit, and optional trend

import React from 'react';

interface MetricCardProps {
    title: string;
    value: number | string;
    unit: string;
    icon: string;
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
                <div className="title">{title}</div>
                <div className="icon">{icon}</div>
            </div>
            <div className="value-container">
                <div className="value">{value}</div>
                <div className="unit">{unit}</div>
            </div>
            {trend !== undefined && (
                <div className="trend">
                    {trend > 0 ? '↗' : '↘'} {Math.abs(trend).toFixed(1)}% ultima ora
                </div>
            )}
        </div>
    );
};
