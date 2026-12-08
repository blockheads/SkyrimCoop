#pragma once

#include <RmlUi_Renderer_GL3.h>

// Match the game's unsupported features using RmlUi's default no-op implementations.
struct WorkbenchRenderer final : RenderInterface_GL3
{
    Rml::TextureHandle LoadTexture(Rml::Vector2i& aDimensions, const Rml::String& acSource) override;
    void EnableClipMask(bool aEnable) override
    {
        RenderInterface_GL3::EnableClipMask(aEnable);
    }
    void RenderToClipMask(Rml::ClipMaskOperation aOperation, Rml::CompiledGeometryHandle aGeometry,
                          Rml::Vector2f aTranslation) override
    {
        RenderInterface_GL3::RenderToClipMask(aOperation, aGeometry, aTranslation);
    }
    Rml::LayerHandle PushLayer() override
    {
        return RenderInterface_GL3::PushLayer();
    }
    void CompositeLayers(Rml::LayerHandle aSource, Rml::LayerHandle aDestination, Rml::BlendMode aBlend,
                         Rml::Span<const Rml::CompiledFilterHandle> aFilters) override
    {
        RenderInterface_GL3::CompositeLayers(aSource, aDestination, aBlend, aFilters);
    }
    void PopLayer() override
    {
        RenderInterface_GL3::PopLayer();
    }
    Rml::TextureHandle SaveLayerAsTexture() override
    {
        return RenderInterface_GL3::SaveLayerAsTexture();
    }
    Rml::CompiledFilterHandle SaveLayerAsMaskImage() override
    {
        return RenderInterface_GL3::SaveLayerAsMaskImage();
    }
    Rml::CompiledFilterHandle CompileFilter(const Rml::String& acName, const Rml::Dictionary& acParameters) override
    {
        return RenderInterface_GL3::CompileFilter(acName, acParameters);
    }
    void ReleaseFilter(Rml::CompiledFilterHandle aFilter) override
    {
        RenderInterface_GL3::ReleaseFilter(aFilter);
    }
    Rml::CompiledShaderHandle CompileShader(const Rml::String& acName, const Rml::Dictionary& acParameters) override
    {
        if (acName != "linear-gradient" && acName != "radial-gradient" && acName != "conic-gradient")
            return {};
        return RenderInterface_GL3::CompileShader(acName, acParameters);
    }
};
