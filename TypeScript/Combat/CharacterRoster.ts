import type { CharacterRules } from "./CharacterRules.js";
import { nanamiStartrailRules } from "./Characters/Nanami/Startrail/NanamiRules.js";

const rulesById = new Map<string, CharacterRules>([
    ["nanami.startrail", nanamiStartrailRules],
]);

// UE 的规则标识是 FName，匹配时同样忽略大小写。
export function findCharacterRules(ruleSetId: string): CharacterRules | undefined {
    return rulesById.get(ruleSetId.toLowerCase());
}
