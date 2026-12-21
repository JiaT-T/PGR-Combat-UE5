export interface CombatComponent {
    readonly RuleSetId: string;
    GetActiveActionId(): string;
    HasBasicFollowUp(): boolean;
    CanRestartBasicAttack(): boolean;
    GetOwner(): {
        GetComponentByClass<T>(componentClass: unknown): T | undefined;
    };
}

export interface CharacterRules {
    // 缓冲输入会再次选招，资源只在起播确认后提交。
    resolveAction(combat: CombatComponent, command: string, phase: string, directional: boolean): string;
    onActionStarted?(combat: CombatComponent, actionId: string, instanceId: bigint): void;
}
