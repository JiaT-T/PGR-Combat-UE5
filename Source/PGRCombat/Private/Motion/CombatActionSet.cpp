#include "Motion/CombatActionSet.h"

#include "Combat/CombatMontageAbility.h"

TSubclassOf<UCombatMontageAbility> UCombatActionSet::FindAbilityClass(FName ActionId, FName FormKey) const
{
    const FCombatFormActionOverrides* Form = FormKey.IsNone() ? nullptr : FormOverrides.Find(FormKey);
    if (Form)
    {
        if (const auto* Ability = Form->Abilities.Find(ActionId))
        {
            return *Ability;
        }
    }
    return Abilities.FindRef(ActionId);
}
