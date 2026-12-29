#include "AudioTypes.h"

AudioMaterial AudioMaterial::Generic()
{
	return { { 0.10f, 0.20f, 0.30f }, 0.05f, { 0.100f, 0.050f, 0.030f } };
}

AudioMaterial AudioMaterial::Concrete()
{
	return { { 0.05f, 0.07f, 0.08f }, 0.05f, { 0.015f, 0.002f, 0.001f } };
}

AudioMaterial AudioMaterial::Brick()
{
	return { { 0.03f, 0.04f, 0.07f }, 0.05f, { 0.015f, 0.015f, 0.015f } };
}

AudioMaterial AudioMaterial::Wood()
{
	return { { 0.11f, 0.07f, 0.06f }, 0.05f, { 0.070f, 0.014f, 0.005f } };
}

AudioMaterial AudioMaterial::Metal()
{
	return { { 0.20f, 0.07f, 0.06f }, 0.05f, { 0.200f, 0.025f, 0.010f } };
}

AudioMaterial AudioMaterial::Glass()
{
	return { { 0.06f, 0.03f, 0.02f }, 0.05f, { 0.060f, 0.044f, 0.011f } };
}

AudioMaterial AudioMaterial::Carpet()
{
	return { { 0.24f, 0.69f, 0.73f }, 0.05f, { 0.020f, 0.005f, 0.003f } };
}

AudioMaterial AudioMaterial::Rock()
{
	return { { 0.13f, 0.20f, 0.24f }, 0.05f, { 0.015f, 0.002f, 0.001f } };
}
