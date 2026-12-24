// The streamed triangles: the vertices the player's boxes, the drops, the chips and a held thing
// push at the pass each frame, and the `begin()` that opens the frame's lists and repairs the
// slot's descriptor set. Split out of vk_skin_pass.cpp at the line cap along the
// responsibility the split follows: that file owns the pipeline, the skin array and the
// upload; this one owns the calling side that fills the list.

#include "src/client/makers/vk_skin_pass.hpp"

#include "src/client/render/vk_pipeline.hpp"

namespace vk1 {

void SkinPass::begin() {
    if (context_ == nullptr) return;
    const uint32_t slot = context_->frame_slot();
    const VkDevice device = context_->device();
    // A rebuilt skin array's old image is safe to free now: this slot's fence was waited in
    // `begin_frame`, so the frame that last bound its view has finished. The other slot's
    // retired entries wait for its own `begin()`.
    for (RetiredSkin& retired : retired_skins_[slot]) {
        if (retired.view != VK_NULL_HANDLE) {
            vkDestroyImageView(device, retired.view, nullptr);
        }
        if (retired.image != VK_NULL_HANDLE) {
            vmaDestroyImage(context_->allocator(), retired.image, retired.allocation);
        }
    }
    retired_skins_[slot].clear();
    vertices_.clear();
    instances_.resize(mob_meshes_.size());
    for (std::vector<MobInstance>& list : instances_) list.clear();
    // A `/texturepack` or compression reload replaces the array's image and sampler behind
    // the same set layout; the descriptor still names the destroyed ones until it is
    // rewritten, and sampling them is whatever the allocator reused the memory for --
    // white, invisible or the old picture, per run. Only this slot's set is touched: the
    // other slot's frame may still be reading it.
    if (blocks_ == nullptr) return;
    const VkImageView skin = skin_view_;
    const VkImageView view = blocks_->view();
    const VkSampler sampler = blocks_->sampler();
    if (skin == bound_skin_view_[slot] && view == bound_block_view_[slot] &&
        sampler == bound_block_sampler_[slot]) {
        return;
    }
    bound_skin_view_[slot] = skin;
    bound_block_view_[slot] = view;
    bound_block_sampler_[slot] = sampler;
    VkDescriptorImageInfo infos[2]{};
    infos[0].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    infos[0].imageView = skin;
    infos[0].sampler = skin_sampler_;
    infos[1].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    infos[1].imageView = view;
    infos[1].sampler = sampler;
    VkWriteDescriptorSet writes[2]{};
    for (int i = 0; i < 2; ++i) {
        writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[i].dstSet = set_[slot];
        writes[i].dstBinding = static_cast<uint32_t>(i);
        writes[i].descriptorCount = 1;
        writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        writes[i].pImageInfo = &infos[i];
    }
    vkUpdateDescriptorSets(device, 2, writes, 0, nullptr);
}

void SkinPass::push_vertex(const farlands::Vec3& p, float u, float v, const float colour[3],
                           int32_t layer, int32_t source, const float light[4]) {
    vertices_.push_back(Vertex{p.x, p.y, p.z, u, v, colour[0], colour[1], colour[2],
                               static_cast<float>(layer), static_cast<float>(source), light[0],
                               light[1], light[2], light[3]});
}

void SkinPass::add_quad(const farlands::Vec3& a, const farlands::Vec3& b,
                        const farlands::Vec3& c, const farlands::Vec3& d,
                        const float uv[4][2], const float colour[3], int32_t layer,
                        int32_t source, const float* light_override) {
    float light[4];
    if (light_override != nullptr) {
        // The caller's own cell light -- a dropped pile is lit by the cell its middle is
        // in, eased, the game's `item_light` instance uniform, not re-read per primitive.
        for (int i = 0; i < 4; ++i) light[i] = light_override[i];
    } else {
        const farlands::Vec3 centre{(a.x + b.x + c.x + d.x) * 0.25f,
                                    (a.y + b.y + c.y + d.y) * 0.25f,
                                    (a.z + b.z + c.z + d.z) * 0.25f};
        light_at(centre, light);
    }
    push_vertex(a, uv[0][0], uv[0][1], colour, layer, source, light);
    push_vertex(b, uv[1][0], uv[1][1], colour, layer, source, light);
    push_vertex(c, uv[2][0], uv[2][1], colour, layer, source, light);
    push_vertex(a, uv[0][0], uv[0][1], colour, layer, source, light);
    push_vertex(c, uv[2][0], uv[2][1], colour, layer, source, light);
    push_vertex(d, uv[3][0], uv[3][1], colour, layer, source, light);
}

void SkinPass::add_triangle(const farlands::Vec3& a, const farlands::Vec3& b,
                            const farlands::Vec3& c, const float uv[3][2],
                            const float colour[3], int32_t layer, int32_t source,
                            const float* light_override) {
    float light[4];
    if (light_override != nullptr) {
        for (int i = 0; i < 4; ++i) light[i] = light_override[i];
    } else {
        const farlands::Vec3 centre{(a.x + b.x + c.x) / 3.0f, (a.y + b.y + c.y) / 3.0f,
                                    (a.z + b.z + c.z) / 3.0f};
        light_at(centre, light);
    }
    push_vertex(a, uv[0][0], uv[0][1], colour, layer, source, light);
    push_vertex(b, uv[1][0], uv[1][1], colour, layer, source, light);
    push_vertex(c, uv[2][0], uv[2][1], colour, layer, source, light);
}

} // namespace vk1
