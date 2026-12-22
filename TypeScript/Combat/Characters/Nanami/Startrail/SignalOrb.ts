import { ENanamiOrbColor, NanamiOrbComponent as OrbComponentClass } from "ue";
import type { CombatComponent } from "../../../CharacterRules.js";

export interface OrbState {
    readonly RedStock: number;
    readonly BlueStock: number;
    readonly Stars: number;
    readonly bBlueFollowUp: boolean;
    readonly bBlueTriplePing: boolean;
    readonly bRedFollowUp: boolean;
    readonly bRedTriplePing: boolean;
}

export interface NanamiOrbComponent {
    // 读取当前角色信号球数据的一份快照。
    GetOrbState(): OrbState;
    // 查询当前同色组实际可消的数量。
    GetPingGroupSize(color: ENanamiOrbColor): number;
    // 脚本选招并提交消耗档位，组件校验库存并维护升阶和超算时限。
    ApplyOrbResult(instanceId: bigint, color: ENanamiOrbColor, spentOrbs: number, effectivePings: number, spentStars: number,
                   opening: boolean): void;
}

const redOrb = {
    color: ENanamiOrbColor.Red,
    opening: "Attack11",
    followUp: "Attack12",
    stockKey: "RedStock",
    followUpKey: "bRedFollowUp",
    triplePingKey: "bRedTriplePing",
} as const;

const blueOrb = {
    color: ENanamiOrbColor.Blue,
    opening: "Attack21",
    followUp: "Attack22",
    stockKey: "BlueStock",
    followUpKey: "bBlueFollowUp",
    triplePingKey: "bBlueTriplePing",
} as const;

const signalOrbs = [redOrb, blueOrb] as const;

// 同色二段需要资格和至少一颗库存球，其他情况都走不耗球的一段。
export function resolveSignalOrb(state: OrbState | undefined, color: ENanamiOrbColor): string {
    const orb = signalOrbs.find(candidate => candidate.color === color);
    if (!orb || !state) {
        return "";
    }
    return state[orb.followUpKey] && state[orb.stockKey] > 0 ? orb.followUp : orb.opening;
}

// 两种颜色分别按各自的一、二段动作匹配，其他动作跳过信号球结算。
export function onOrbStarted(combat: CombatComponent, actionId: string, instanceId: bigint): void {
    const action = actionId.toLowerCase();
    const orb = signalOrbs.find(candidate =>
        candidate.opening.toLowerCase() === action || candidate.followUp.toLowerCase() === action);
    if (!orb) {
        return;
    }

    const orbs = combat.GetOwner().GetComponentByClass<NanamiOrbComponent>(OrbComponentClass.StaticClass());
    if (!orbs) {
        return;
    }
    const state = orbs.GetOrbState();
    const triple = state[orb.triplePingKey];
    if (action === orb.opening.toLowerCase()) {
        // 原包按本色库存决定是否施加二段 Buff；零球起手不刷新已有计时。
        if (state[orb.stockKey] > 0) {
            orbs.ApplyOrbResult(instanceId, orb.color, 0, 0, 0, true);
        }
        return;
    }

    const stock = state[orb.stockKey];
    if (!state[orb.followUpKey] || stock < 1) {
        return;
    }

    const spent = triple ? 1 : Math.min(stock, orbs.GetPingGroupSize(orb.color));
    const spentStars = Math.min(1, state.Stars);
    orbs.ApplyOrbResult(instanceId, orb.color, spent, triple ? 3 : spent, spentStars, false);
}
