/*
 * NtlD3dxMathMac.c - the D3DX math functions that plain C code (RenderWare) links against (macOS only).
 * Row vectors: v' = v * M, Direct3D's convention. The C++ client uses the inline versions of d3dx9math.h.
 */
#ifdef __APPLE__

typedef struct { float m[4][4]; } NtlMatrix;
typedef struct { float x, y, z; } NtlVector3;

NtlMatrix* D3DXMatrixMultiply(NtlMatrix* out, const NtlMatrix* first, const NtlMatrix* second)
{
	NtlMatrix result;
	int row, column;
	for (row = 0; row < 4; ++row)
		for (column = 0; column < 4; ++column)
			result.m[row][column] = first->m[row][0] * second->m[0][column] + first->m[row][1] * second->m[1][column]
								  + first->m[row][2] * second->m[2][column] + first->m[row][3] * second->m[3][column];
	*out = result;
	return out;
}

NtlMatrix* D3DXMatrixTranspose(NtlMatrix* out, const NtlMatrix* source)
{
	NtlMatrix result;
	int row, column;
	for (row = 0; row < 4; ++row)
		for (column = 0; column < 4; ++column)
			result.m[row][column] = source->m[column][row];
	*out = result;
	return out;
}

NtlMatrix* D3DXMatrixMultiplyTranspose(NtlMatrix* out, const NtlMatrix* first, const NtlMatrix* second)
{
	D3DXMatrixMultiply(out, first, second);
	return D3DXMatrixTranspose(out, out);
}

NtlVector3* D3DXVec3TransformCoord(NtlVector3* out, const NtlVector3* vector, const NtlMatrix* matrix)
{
	float x = vector->x, y = vector->y, z = vector->z;
	float w = x * matrix->m[0][3] + y * matrix->m[1][3] + z * matrix->m[2][3] + matrix->m[3][3];
	float inverse = w != 0.0f ? 1.0f / w : 0.0f;
	out->x = (x * matrix->m[0][0] + y * matrix->m[1][0] + z * matrix->m[2][0] + matrix->m[3][0]) * inverse;
	out->y = (x * matrix->m[0][1] + y * matrix->m[1][1] + z * matrix->m[2][1] + matrix->m[3][1]) * inverse;
	out->z = (x * matrix->m[0][2] + y * matrix->m[1][2] + z * matrix->m[2][2] + matrix->m[3][2]) * inverse;
	return out;
}

NtlVector3* D3DXVec3TransformNormal(NtlVector3* out, const NtlVector3* vector, const NtlMatrix* matrix)
{
	float x = vector->x, y = vector->y, z = vector->z;
	out->x = x * matrix->m[0][0] + y * matrix->m[1][0] + z * matrix->m[2][0];
	out->y = x * matrix->m[0][1] + y * matrix->m[1][1] + z * matrix->m[2][1];
	out->z = x * matrix->m[0][2] + y * matrix->m[1][2] + z * matrix->m[2][2];
	return out;
}


/* OutputDebugStringA for plain C callers (the C++ layer has its own with C++ linkage) */
#include <stdio.h>
void OutputDebugStringA(const char* text) { if (text) fputs(text, stderr); }

#endif
