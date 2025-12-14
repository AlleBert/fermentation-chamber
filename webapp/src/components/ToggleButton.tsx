// ToggleButton Component
// Elegant toggle switch for manual controls

import React from 'react';

interface ToggleButtonProps {
    label: string;
    value: boolean;
    onChange: (value: boolean) => void;
    disabled?: boolean;
}

export const ToggleButton: React.FC<ToggleButtonProps> = ({
    label,
    value,
    onChange,
    disabled = false
}) => {
    return (
        <button
            onClick={() => onChange(!value)}
            disabled={disabled}
            className={`toggle-button ${value ? 'active' : ''}`}
        >
            <div className="content">
                <span className="label">{label}</span>
                <div className="switch">
                    <div className="switch-handle" />
                </div>
            </div>
        </button>
    );
};
