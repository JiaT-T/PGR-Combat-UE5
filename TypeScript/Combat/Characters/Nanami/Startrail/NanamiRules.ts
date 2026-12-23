import type { CharacterRules, CombatComponent } from "../../../CharacterRules.js";
import { resolveBasicAttack } from "./BasicAttack.js";
import { ENanamiOrbColor, ENanamiWeaponForm, NanamiFormComponent, NanamiOrbComponent as OrbComponentClass } from "ue";
import { NanamiOrbComponent, onOrbStarted, resolveSignalOrb } from "./SignalOrb.js";
import { NanamiForm, resolveYellowOrb } from "./YellowOrb.js";

export const nanamiStartrailRules: CharacterRules = {
    resolveAction: resolveNanamiAction,
    onActionStarted: onOrbStarted,
};

// 按输入指令分派七实的动作规则，未知指令返回空动作。
function resolveNanamiAction(combat: CombatComponent, command: string, phase: string, directional: boolean): string {
    if (command === "Dodge" && phase === "Pressed") {
        return directional ? "DodgeTravel" : "DodgeBack";
    }
    const form = combat.GetOwner().GetComponentByClass<NanamiForm>(NanamiFormComponent.StaticClass());
    if (command === "Ultimate" && phase === "Pressed" && form) {
        return form.GetWeaponForm() === ENanamiWeaponForm.ShieldAxe ? "Attack52" : "Attack51";
    }
    if (command === "BasicAttack" || command === "YellowOrb") {
        if (command === "YellowOrb") {
            return form ? resolveYellowOrb(form, phase) : "";
        }
        const shieldAxe = form?.GetWeaponForm() === ENanamiWeaponForm.ShieldAxe;
        if (phase === "Pressed" && shieldAxe && form) {
            const resume = form.GetAxeDodgeFollowUp();
            if (resume && resume.toLowerCase() !== "none") return resume;
        }
        return resolveBasicAttack(phase, combat.GetActiveActionId(), shieldAxe, combat.HasBasicFollowUp(),
            phase === "Pressed" && combat.CanRestartBasicAttack());
    }

    if ((command === "RedOrb" || command === "BlueOrb") && phase === "Pressed") {
        if (!form?.CanUseRedBlueOrbs()) {
            return "";
        }
        const orbs = combat.GetOwner().GetComponentByClass<NanamiOrbComponent>(OrbComponentClass.StaticClass());
        const color = command === "RedOrb" ? ENanamiOrbColor.Red : ENanamiOrbColor.Blue;
        return resolveSignalOrb(orbs?.GetOrbState(), color);
    }

    return "";
}
