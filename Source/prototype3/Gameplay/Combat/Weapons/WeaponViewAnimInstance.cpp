#include "Gameplay/Combat/Weapons/WeaponViewAnimInstance.h"

#include "Animation/AnimInstanceProxy.h"
#include "Animation/AnimNodeBase.h"
#include "BonePose.h"
#include "TwoBoneIK.h"

namespace
{
/** The shoulder follows the hand by up to this many degrees when the arm alone is too short. */
constexpr float MaxShoulderTurn = 35;
/** Keeps the elbow from locking straight. */
constexpr float FullReach = .985f;

struct FWeaponViewProxy : FAnimInstanceProxy
{
	using FAnimInstanceProxy::FAnimInstanceProxy;

	virtual bool Evaluate_WithRoot(FPoseContext& Output, FAnimNode_Base* Root) override
	{
		EvaluateAnimationNode_WithRoot(Output, Root);
		PlaceLeftHand(Output);
		return true;
	}

private:
	static FCompactPoseBoneIndex Find(const FBoneContainer& Bones, FName Name)
	{
		const int32 Index = Bones.GetPoseBoneIndexForBoneName(Name);
		return Index == INDEX_NONE ? FCompactPoseBoneIndex(INDEX_NONE) : Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Index));
	}

	static void PlaceLeftHand(FPoseContext& Output)
	{
		static const FName Curves[] = { TEXT("LeftHand_X"), TEXT("LeftHand_Y"), TEXT("LeftHand_Z"),
			TEXT("LeftHand_QX"), TEXT("LeftHand_QY"), TEXT("LeftHand_QZ"), TEXT("LeftHand_QW") };
		static const FName WeightCurve(TEXT("LeftHand_Weight"));
		// Curves fade in and out with their clip, so dividing by the total weight gives back the stored place.
		const float Weight = Output.Curve.Get(WeightCurve);
		if (Weight < .01f) return;
		double Value[7];
		for (int32 Index = 0; Index < 7; ++Index) Value[Index] = Output.Curve.Get(Curves[Index]) / Weight;
		FQuat Turn(Value[3], Value[4], Value[5], Value[6]);
		if (Turn.SizeSquared() < .01) return;
		Turn.Normalize();

		const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
		const FCompactPoseBoneIndex RightHand = Find(Bones, TEXT("hand_r")), Clavicle = Find(Bones, TEXT("clavicle_l")),
			Upper = Find(Bones, TEXT("upperarm_l")), Lower = Find(Bones, TEXT("lowerarm_l")), Hand = Find(Bones, TEXT("hand_l"));
		for (const FCompactPoseBoneIndex Bone : { RightHand, Clavicle, Upper, Lower, Hand }) if (Bone.GetInt() == INDEX_NONE) return;
		if (Bones.GetParentBoneIndex(Upper) != Clavicle || Bones.GetParentBoneIndex(Lower) != Upper || Bones.GetParentBoneIndex(Hand) != Lower) return;

		auto InMesh = [&](FCompactPoseBoneIndex Bone)
		{
			FTransform Result = Output.Pose[Bone];
			for (Bone = Bones.GetParentBoneIndex(Bone); Bone.GetInt() != INDEX_NONE; Bone = Bones.GetParentBoneIndex(Bone)) Result *= Output.Pose[Bone];
			return Result;
		};
		const FTransform Target = FTransform(Turn, FVector(Value[0], Value[1], Value[2])) * InMesh(RightHand);
		const FTransform Chest = InMesh(Bones.GetParentBoneIndex(Clavicle));
		FTransform Collar = Output.Pose[Clavicle] * Chest;
		const float Alpha = FMath::Min(Weight, 1.f);
		const FVector Goal = FMath::Lerp((Output.Pose[Hand] * Output.Pose[Lower] * Output.Pose[Upper] * Collar).GetLocation(), Target.GetLocation(), Alpha);

		// Turn the collar bone towards the hand until the arm is long enough.
		const double Reach = (Output.Pose[Lower].GetLocation().Size() + Output.Pose[Hand].GetLocation().Size()) * FullReach;
		const FVector Shoulder = Collar.TransformPosition(Output.Pose[Upper].GetLocation()) - Collar.GetLocation(), ToGoal = Goal - Collar.GetLocation();
		const double Arm = Shoulder.Size(), Far = ToGoal.Size();
		if (Arm > 1 && Far > 1 && FVector::Dist(Shoulder, ToGoal) > Reach)
		{
			const double Wanted = FMath::Acos(FMath::Clamp((Arm * Arm + Far * Far - Reach * Reach) / (2 * Arm * Far), -1., 1.));
			const double Angle = FMath::Acos(FMath::Clamp(Shoulder.Dot(ToGoal) / (Arm * Far), -1., 1.));
			const FVector Axis = Shoulder.Cross(ToGoal).GetSafeNormal();
			Collar.SetRotation(FQuat(Axis, FMath::Clamp(Angle - Wanted, 0., FMath::DegreesToRadians(double(MaxShoulderTurn)))) * Collar.GetRotation());
		}

		FTransform UpperArm = Output.Pose[Upper] * Collar, LowerArm = Output.Pose[Lower] * UpperArm, LeftHand = Output.Pose[Hand] * LowerArm;
		const FVector Elbow = LowerArm.GetLocation();
		AnimationCore::SolveTwoBoneIK(UpperArm, LowerArm, LeftHand, Elbow, Goal, false, 1, 1);
		LeftHand.SetRotation(FQuat::Slerp(LeftHand.GetRotation(), Target.GetRotation(), Alpha));
		Output.Pose[Clavicle].SetRotation(Collar.GetRelativeTransform(Chest).GetRotation());
		Output.Pose[Upper].SetRotation(UpperArm.GetRelativeTransform(Collar).GetRotation());
		Output.Pose[Lower].SetRotation(LowerArm.GetRelativeTransform(UpperArm).GetRotation());
		Output.Pose[Hand].SetRotation(LeftHand.GetRelativeTransform(LowerArm).GetRotation());
	}
};
}

FAnimInstanceProxy* UWeaponViewAnimInstance::CreateAnimInstanceProxy()
{
	return new FWeaponViewProxy(this);
}
