#pragma once

#include "Animation/AnimInstance.h"
#include "WeaponViewAnimInstance.generated.h"

/**
 * Parent of ABP_FP_Weapon, which poses the first-person arms. The body's own pose bends the left arm a little
 * differently at every view angle, so the clips for two-handed guns store where the left hand belongs, seen from
 * the right hand, in the curves LeftHand_*. The arm then reaches for that spot. Other clips are not affected.
 */
UCLASS()
class UWeaponViewAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;
};
