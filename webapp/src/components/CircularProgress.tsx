// CircularProgress Component
// SVG-based circular progress indicator for temperature display

import React from 'react';

interface CircularProgressProps {
    value: number;
    max: number;
    label: string;
}

export const CircularProgress: React.FC<CircularProgressProps> = ({
    value,
    max,
    label
}) => {
    const percentage = (value / max) * 100;
    const circumference = 2 * Math.PI * 45;
    const strokeDashoffset = circumference - (percentage / 100) * circumference;

    return (
        <div style={{ display: 'flex', flexDirection: 'column', alignItems: 'center' }}>
            <svg
                style={{ transform: 'rotate(-90deg)' }}
                width="120"
                height="120"
            >
                {/* Background circle */}
                <circle
                    cx="60"
                    cy="60"
                    r="45"
                    stroke="var(--color-cream-dark)"
                    strokeWidth="8"
                    fill="none"
                />
                {/* Progress circle */}
                <circle
                    cx="60"
                    cy="60"
                    r="45"
                    stroke="var(--color-rose)"
                    strokeWidth="8"
                    fill="none"
                    strokeDasharray={circumference}
                    strokeDashoffset={strokeDashoffset}
                    strokeLinecap="round"
                    style={{ transition: 'stroke-dashoffset 0.5s ease' }}
                />
                {/* Value text */}
                <text
                    x="60"
                    y="60"
                    textAnchor="middle"
                    dy="7"
                    fontSize="24"
                    fill="var(--color-sand)"
                    style={{ transform: 'rotate(90deg)', transformOrigin: 'center' }}
                >
                    {value.toFixed(1)}°
                </text>
            </svg>
            <span style={{
                marginTop: '8px',
                fontSize: '14px',
                color: 'var(--color-gray-500)'
            }}>
                {label}
            </span>
        </div>
    );
};
