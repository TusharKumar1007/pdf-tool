#include "engines/rendering/PageCache.hpp"
#include "engines/rendering/RenderQueue.hpp"

#include <QImage>
#include <gtest/gtest.h>

namespace {

TEST(PageCacheTest, EnforcesByteBudgetAndLruOrder) {
    // 10x10 ARGB32 image = 400 bytes
    QImage img(10, 10, QImage::Format_ARGB32);
    img.fill(Qt::white);
    const size_t oneSize = static_cast<size_t>(img.sizeInBytes());

    pdfstudio::PageCache cache(oneSize * 2);

    pdfstudio::PageCacheKey k1{1, 0, 100, pdfstudio::ReadingMode::Light, false};
    pdfstudio::PageCacheKey k2{1, 1, 100, pdfstudio::ReadingMode::Light, false};
    pdfstudio::PageCacheKey k3{1, 2, 100, pdfstudio::ReadingMode::Light, false};

    cache.put(k1, img);
    cache.put(k2, img);
    EXPECT_EQ(cache.entryCount(), 2u);

    // Touch k1 so k2 becomes least-recently-used
    ASSERT_TRUE(cache.get(k1).has_value());

    cache.put(k3, img);
    EXPECT_EQ(cache.entryCount(), 2u);
    EXPECT_TRUE(cache.get(k1).has_value());
    EXPECT_FALSE(cache.get(k2).has_value());
    EXPECT_TRUE(cache.get(k3).has_value());

    cache.evictDocument(1);
    EXPECT_EQ(cache.entryCount(), 0u);
    EXPECT_EQ(cache.usedBytes(), 0u);
}

TEST(RenderQueueTest, PrioritizesVisibleOverThumbnailAndDropsStale) {
    pdfstudio::RenderQueue q;
    q.setActiveGeneration(1, 2, false);

    pdfstudio::RenderJob stale;
    stale.docId = 1;
    stale.pageIndex = 0;
    stale.priority = pdfstudio::RenderPriority::Visible;
    stale.generation = 1;
    q.enqueue(stale);

    pdfstudio::RenderJob thumb;
    thumb.docId = 1;
    thumb.pageIndex = 1;
    thumb.isThumbnail = true;
    thumb.priority = pdfstudio::RenderPriority::Thumbnail;
    thumb.generation = 0;
    q.enqueue(thumb);

    pdfstudio::RenderJob visible;
    visible.docId = 1;
    visible.pageIndex = 2;
    visible.priority = pdfstudio::RenderPriority::Visible;
    visible.generation = 2;
    q.enqueue(visible);

    auto first = q.popWait();
    ASSERT_TRUE(first.has_value());
    EXPECT_EQ(first->pageIndex, 2); // stale (gen 1) skipped, visible (gen 2) wins over thumb

    auto second = q.popWait();
    ASSERT_TRUE(second.has_value());
    EXPECT_EQ(second->pageIndex, 1);
}

} // namespace
