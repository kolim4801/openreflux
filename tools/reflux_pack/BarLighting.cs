using System.Numerics;
using CUE4Parse.UE4.Assets.Exports;
using Newtonsoft.Json.Linq;

namespace RefluxPack;

internal sealed class BarLighting
{
    private record Spot(Vector3 Position, Vector3 Direction, Vector3 Power,
        float Inner, float Outer, float RadiusSquared, bool InverseSquared, bool CastsShadow, float SoftRadius);

    private readonly Vector3 directionalColor;
    private readonly Vector3 directionalDirection;
    private readonly Spot[] spots;
    private readonly bool sunCastsShadow;

    private BarLighting(Vector3 directionalColor, Vector3 directionalDirection, Spot[] spots, bool sunCastsShadow)
    {
        this.directionalColor = directionalColor;
        this.directionalDirection = directionalDirection;
        this.spots = spots;
        this.sunCastsShadow = sunCastsShadow;
    }

    public static BarLighting? Read(UObject[] exports, string scene = "bar")
    {
        Vector3 sunColor = Vector3.Zero, sunDirection = Vector3.UnitY;
        var spots = new List<Spot>();
        bool sunCastsShadow = false;
        foreach (var component in exports)
        {
            if (component.ExportType is not ("DirectionalLightComponent" or "SpotLightComponent") ||
                component.GetOrDefault<bool>("bHiddenInGame") ||
                BarLayout.Property(component, "bVisible")?.Value<bool>() == false)
                continue;

            float intensity = component.GetOrDefault<float>("Intensity");
            if (!(intensity > 0) || !float.IsFinite(intensity))
                continue;
            var world = BarLayout.WorldTransform(component);
            var position = PortAxes(world.Translation) * 0.01f;
            var direction = Vector3.Normalize(PortAxes(Vector3.TransformNormal(Vector3.UnitX, world)));
            if (!float.IsFinite(position.LengthSquared()) || !float.IsFinite(direction.LengthSquared()))
                continue;
            var color = Color(BarLayout.Property(component, "LightColor"));
            bool castsShadow = BarLayout.Property(component, "CastShadows")?.Value<bool>() != false;

            // The native renderer uses a fixed indoor exposure for the installed light rig.
            if (component.ExportType == "DirectionalLightComponent")
            {
                sunColor = color * intensity * 0.023f;
                sunDirection = -direction;
                sunCastsShadow = castsShadow;
                continue;
            }

            float outer = Number(component, "OuterConeAngle", 44);
            float inner = Number(component, "InnerConeAngle", 0);
            outer = Math.Clamp(outer, 1, 89.0f);
            inner = Math.Clamp(inner, 0, outer - 0.1f);
            float radius = Number(component, "AttenuationRadius", 1000) * 0.01f;
            if (!(radius is > 0.05f and <= 100) || !float.IsFinite(outer) || !float.IsFinite(inner) ||
                position.X is < -8.1f or > 8.0f || position.Z is < -6.5f or > 2.5f ||
                position.Y is < -0.9f or > 4.5f)
                continue;

            bool inverseSquared = BarLayout.Property(component, "bUseInverseSquaredFalloff")?.Value<bool>() ?? true;
            const float radians = MathF.PI / 180;
            float outerCos = MathF.Cos(outer * radians);
            string? units = BarLayout.Property(component, "IntensityUnits")?.Value<string>();
            if (units?.EndsWith("::Lumens", StringComparison.Ordinal) == true)
                intensity /= 2 * MathF.PI * (1 - outerCos);
            spots.Add(new Spot(position, direction, color * (0.00020f * intensity),
                MathF.Cos(inner * radians), outerCos, radius * radius, inverseSquared, castsShadow,
                Math.Clamp(Number(component, "SoftSourceRadius", 0) * .01f, 0, 5)));
        }
        if (sunColor == Vector3.Zero || spots.Count == 0)
            return null;
        Console.WriteLine($"Imported {scene} lighting: one directional light and {spots.Count} local spotlights.");
        return new BarLighting(sunColor, sunDirection, spots.ToArray(), sunCastsShadow);
    }

    internal int SpotCount => spots.Length;

    internal void WriteRig(BinaryWriter writer)
    {
        void Vector(Vector3 value, float last)
        {
            writer.Write(value.X);
            writer.Write(value.Y);
            writer.Write(value.Z);
            writer.Write(last);
        }
        Vector(directionalColor,0);
        Vector(directionalDirection,0);
        foreach (var spot in spots)
        {
            Vector(spot.Position,spot.InverseSquared ? spot.RadiusSquared : -spot.RadiusSquared);
            Vector(spot.Direction,spot.Inner);
            Vector(spot.Power,spot.Outer);
        }
    }

    internal float Shadow(Vector3 point, BarShadows geometry)
    {
        float sun = Luma(directionalColor);
        float available = .036f + sun;
        float blocked = sunCastsShadow && geometry.Blocked(point, directionalDirection, 28) ? sun : 0;
        foreach (var spot in spots)
        {
            var toward = spot.Position - point;
            float distanceSquared = toward.LengthSquared();
            if (!(distanceSquared > .0001f && distanceSquared < spot.RadiusSquared))
                continue;
            float distance = MathF.Sqrt(distanceSquared);
            toward /= distance;
            float energy = Luma(spot.Power) * Attenuation(spot, toward, distanceSquared);
            if (energy <= 1e-5f)
                continue;
            available += energy;
            if (spot.CastsShadow && geometry.Blocked(point, toward, distance - .04f))
                blocked += energy;
        }
        // Keep indirect fill and soften the native display-space shadow near occluders.
        return Math.Clamp(MathF.Pow(1 - .86f * blocked / available, 1 / 2.2f), .45f, 1);
    }

    internal Vector3 DominantDirection(Vector3 point)
    {
        Vector3 sum = directionalDirection * Luma(directionalColor);
        foreach (var spot in spots)
        {
            var toward = spot.Position - point;
            float distanceSquared = toward.LengthSquared();
            if (!(distanceSquared > .0001f && distanceSquared < spot.RadiusSquared))
                continue;
            toward /= MathF.Sqrt(distanceSquared);
            sum += toward * (Luma(spot.Power) * Attenuation(spot, toward, distanceSquared));
        }
        return sum.LengthSquared() > 1e-8f ? Vector3.Normalize(sum) : directionalDirection;
    }

    private static float Luma(Vector3 color) => Vector3.Dot(color, new Vector3(.2126f, .7152f, .0722f));

    private static float Attenuation(Spot spot, Vector3 toward, float distanceSquared)
    {
        float cone = Math.Clamp((Vector3.Dot(-toward, spot.Direction) - spot.Outer) / (spot.Inner - spot.Outer), 0, 1);
        float cutoff = 1 - distanceSquared / spot.RadiusSquared;
        float strength = cone * cone * cutoff * cutoff;
        return spot.InverseSquared ? strength / MathF.Max(.25f, distanceSquared) : strength;
    }

    public Vector3 Bake(Vector3 position, Vector3 normal, BarShadows? occluders = null,
        float ambientScale = 1, float directScale = 1, float shadowNear = .19f, bool softShadows = false)
    {
        var irradiance = new Vector3(0.040f, 0.028f, 0.034f) * ambientScale;
        float sunlight = MathF.Max(0, Vector3.Dot(normal, directionalDirection));
        if (sunlight > 0 && !(sunCastsShadow && occluders?.Blocked(position, directionalDirection, 28, shadowNear) == true))
            irradiance += directionalColor * (sunlight * directScale);
        foreach (var spot in spots)
        {
            var toward = spot.Position - position;
            float distanceSquared = toward.LengthSquared();
            if (!(distanceSquared > 0.0001f && distanceSquared < spot.RadiusSquared))
                continue;
            float distance = MathF.Sqrt(distanceSquared);
            toward /= distance;
            float lambert = Vector3.Dot(toward, normal);
            if (lambert <= 0)
                continue;
            float strength = lambert * Attenuation(spot, toward, distanceSquared);
            if (strength <= 0)
                continue;
            float visible = 1;
            if (spot.CastsShadow && occluders is not null)
                visible = softShadows && spot.SoftRadius > 0
                    ? SoftVisibility(spot, occluders, position, shadowNear)
                    : occluders.Blocked(position, toward, distance - .04f, shadowNear) ? 0 : 1;
            irradiance += spot.Power * (strength * directScale * visible);
        }
        var mapped = irradiance / (Vector3.One + irradiance);
        return new Vector3(Display(mapped.X), Display(mapped.Y), Display(mapped.Z));

        static float Display(float value) => MathF.Pow(value, 1.0f / 2.2f);
    }

    private static float SoftVisibility(Spot spot, BarShadows scene, Vector3 position, float near)
    {
        // Sample the authored source radius as a sphere. The central ray alone
        // misses the parts of a wide light that are visible past the window frame.
        var axis = MathF.Abs(spot.Direction.Y) < .9f ? Vector3.UnitY : Vector3.UnitX;
        var right = Vector3.Normalize(Vector3.Cross(spot.Direction, axis));
        var up = Vector3.Cross(right, spot.Direction);
        int visible = 0;
        const int count = 12;
        for (int i = 0; i < count; ++i)
        {
            float axial = 1 - 2 * (i + .5f) / count;
            float ring = MathF.Sqrt(1 - axial * axial);
            float phi = 2.39996323f * i;
            var offset = spot.Direction * axial + ring * (MathF.Cos(phi) * right + MathF.Sin(phi) * up);
            var toward = spot.Position + spot.SoftRadius * offset - position;
            float distance = toward.Length();
            if (distance <= near || !scene.Blocked(position, toward / distance, distance - .04f, near))
                ++visible;
        }
        return visible / (float)count;
    }

    private static float Number(UObject obj, string name, float fallback) =>
        BarLayout.Property(obj, name)?.Value<float>() ?? fallback;

    private static Vector3 PortAxes(Vector3 point) => new(point.X, point.Z, point.Y);

    private static Vector3 Color(JToken? value)
    {
        static float Linear(float code) => MathF.Pow(Math.Clamp(code / 255, 0, 1), 2.2f);
        return new Vector3(Linear(value?["R"]?.Value<float>() ?? 255),
            Linear(value?["G"]?.Value<float>() ?? 255), Linear(value?["B"]?.Value<float>() ?? 255));
    }
}
