// SliderControl Component
// Elegant slider with gradient fill for setpoint control

import React from 'react';

interface SliderControlProps {
    label: string;
    value: number;
    onChange: (value: number) => void;
    min: number;
    max: number;
    unit: string;
    step?: number;
}

export const SliderControl: React.FC<SliderControlProps> = ({
    label,
    value,
    onChange,
    min,
    max,
    unit,
    step = 1
}) => {
    const percentage = ((value - min) / (max - min)) * 100;

    return (
        <div className="slider-control">
            <div className="header" style={{ marginBottom: '12px' }}>
                <span className="label">{label}</span>
                <div className="value-input-wrapper">
                    <input
                        type="number"
                        className="value-input"
                        value={value}
                        onChange={(e) => {
                            const val = parseFloat(e.target.value);
                            if (!isNaN(val)) onChange(val);
                        }}
                        min={min}
                        max={max}
                        step={step}
                    />
                    <span className="unit">{unit}</span>
                </div>
            </div>
            <input
                type="range"
                min={min}
                max={max}
                value={value}
                step={step}
                onChange={(e) => onChange(Number(e.target.value))}
                style={{
                    background: `linear-gradient(to right, var(--color-rose) 0%, var(--color-rose) ${percentage}%, var(--color-gray-200) ${percentage}%, var(--color-gray-200) 100%)`
                }}
            />
            <div className="range-labels">
                <span>{min}{unit}</span>
                <span>{max}{unit}</span>
            </div>
        </div>
    );
};
