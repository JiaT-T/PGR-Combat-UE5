import { argv } from "puerts";
import { findCharacterRules } from "../Combat/CharacterRoster.js";
import type { CharacterRules } from "../Combat/CharacterRules.js";

interface CombatScriptHost {
    RuleSetLookup: {
        Bind(callback: (ruleSetId: string) => boolean): void;
    };
    ActionResolver: {
        Bind(callback: CharacterRules["resolveAction"]): void;
    };
    ActionStarted: {
        Bind(callback: NonNullable<CharacterRules["onActionStarted"]>): void;
    };
    // 通知原生宿主，脚本已完成选招规则的注册。
    ConfirmStartup(): void;
}

const host = argv.getByName("CombatHost") as CombatScriptHost | undefined;
if (!host) {
    throw new Error("Missing CombatHost startup argument");
}

host.RuleSetLookup.Bind(id => findCharacterRules(id) !== undefined);
host.ActionResolver.Bind((combat, command, phase, directional) =>
    findCharacterRules(combat.RuleSetId)?.resolveAction(combat, command, phase, directional) ?? "");
host.ActionStarted.Bind((combat, actionId, instanceId) =>
    findCharacterRules(combat.RuleSetId)?.onActionStarted?.(combat, actionId, instanceId));
host.ConfirmStartup();
