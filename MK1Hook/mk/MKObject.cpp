#include "MKObject.h"

void MKObject::GetPos(FVector* dest)
{
	int64 obj = *(int64*)((int64)this + 312);
	*dest = *(FVector*)(obj + 292);
}

bool MKObject::TryGetPos(FVector* dest)
{
	if (!dest)
		return false;

	// The actor is obtained from the live Unreal level actor list.
	// Still guard the secondary transform pointer before dereferencing it.
	int64 obj = *(int64*)((int64)this + 312);
	if (!obj)
		return false;

	FVector* position = (FVector*)(obj + 292);
	if (!position)
		return false;

	*dest = *position;
	return true;
}
