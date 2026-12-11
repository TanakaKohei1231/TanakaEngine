#include "Object3d.hlsli"

struct Material
{
	float32_t4 color;
	int32_t lightingType;
	float32_t4x4 uvTransform;
	float32_t shininess;
};

struct DirectionalLight
{
	float32_t4 color;
	float32_t3 direction;
	float32_t intensity;
};

struct Camera
{
	float32_t3 worldPosition;
	float32_t padding;
};

ConstantBuffer<Material> gMaterial : register(b0);
ConstantBuffer<DirectionalLight> gDirectionalLight : register(b1);
ConstantBuffer<Camera> gCamera : register(b2);
Texture2D<float32_t4> gTexture : register(t0);
SamplerState gSampler : register(s0);

struct PixelShaderOutput
{
	float32_t4 color : SV_TARGET0;
};

PixelShaderOutput main(VertexShaderOutput input)
{
	PixelShaderOutput output;

	float32_t4 transformedUV = mul(float32_t4(input.texcoord, 0.0f, 1.0f), gMaterial.uvTransform);

	float32_t4 textureColor = gTexture.Sample(gSampler, transformedUV.xy);
	output.color = gMaterial.color * textureColor;

	if (gMaterial.lightingType != 0)
	{
		float32_t3 normal = normalize(input.normal);
		float32_t3 toLight = -gDirectionalLight.direction;
		float32_t nDotL = dot(normal, toLight);
		float32_t diffuseFactor = saturate(nDotL);

		// C++ の LIGHTING_HALF_LAMBERT
		if (gMaterial.lightingType == 2)
		{
			float32_t halfLambert = saturate(nDotL * 0.5f + 0.5f);
			diffuseFactor = halfLambert * halfLambert;
		}

		float32_t specularFactor = 0.0f;
		if (nDotL > 0.0f)
		{
			float32_t3 toEye = normalize(gCamera.worldPosition - input.worldPosition);
			float32_t3 reflected = reflect(-toLight, normal);
			specularFactor = pow(saturate(dot(reflected, toEye)), gMaterial.shininess);
		}

		float32_t3 lightColor = gDirectionalLight.color.rgb * gDirectionalLight.intensity;
		output.color.rgb = (output.color.rgb * diffuseFactor + specularFactor) * lightColor;
	}

	if (output.color.a == 0.0f)
	{
		discard;
	}

	return output;
}