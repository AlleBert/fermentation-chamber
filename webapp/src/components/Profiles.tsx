// Profiles Component
// Manage fermentation profiles

import { useState } from 'react';

interface Profile {
    id: number;
    name: string;
    temp: number;
    humidity: number;
    duration: number;
}

interface ProfilesProps {
    onApplyProfile: (temp: number, humidity: number) => void;
}

export function Profiles({ onApplyProfile }: ProfilesProps) {
    const [profiles, setProfiles] = useState<Profile[]>([
        { id: 1, name: 'Croissant', temp: 26, humidity: 75, duration: 3 },
        { id: 2, name: 'Pane', temp: 28, humidity: 78, duration: 2 },
        { id: 3, name: 'Panettone', temp: 30, humidity: 80, duration: 4 }
    ]);

    const handleSelectProfile = (profile: Profile) => {
        if (confirm(`Applicare il profilo "${profile.name}"?`)) {
            onApplyProfile(profile.temp, profile.humidity);
        }
    };

    const handleDeleteProfile = (id: number) => {
        if (confirm('Eliminare questo profilo?')) {
            setProfiles(profiles.filter(p => p.id !== id));
        }
    };

    return (
        <div>
            <div className="profiles-header">
                <div>
                    <h1 className="page-title">Profili di Lievitazione</h1>
                    <p className="page-subtitle">Gestisci i tuoi profili personalizzati</p>
                </div>
                <button className="btn btn-secondary">
                    + Nuovo Profilo
                </button>
            </div>

            <div className="grid-3">
                {profiles.map(profile => (
                    <div
                        key={profile.id}
                        className="profile-card"
                        onClick={() => handleSelectProfile(profile)}
                    >
                        <div className="header">
                            <h3 className="name">{profile.name}</h3>
                            <div className="actions">
                                <button
                                    onClick={(e) => {
                                        e.stopPropagation();
                                        alert('Modifica non ancora implementata');
                                    }}
                                >
                                    ✏️
                                </button>
                                <button
                                    onClick={(e) => {
                                        e.stopPropagation();
                                        handleDeleteProfile(profile.id);
                                    }}
                                >
                                    🗑️
                                </button>
                            </div>
                        </div>
                        <div className="details">
                            <div className="detail-item">
                                <span>🌡️</span>
                                <span>{profile.temp}°C</span>
                            </div>
                            <div className="detail-item">
                                <span>💧</span>
                                <span>{profile.humidity}%</span>
                            </div>
                            <div className="detail-item">
                                <span>⏱️</span>
                                <span>{profile.duration}h</span>
                            </div>
                        </div>
                    </div>
                ))}
            </div>
        </div>
    );
}
