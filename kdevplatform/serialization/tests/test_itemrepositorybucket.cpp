#include "itemrepositorytestbase.h"
#include "itemrepositoryitem.h"

#include <QTest>

#define DEBUG_ITEMREPOSITORY_LOADING 1

#include "serialization/itemrepository.h"

using namespace KDevelop;

class TestItemRepository : public ItemRepositoryTestBase
{
    Q_OBJECT

private:
    using Repo = ItemRepository<TestItem, TestItemRequest>;
    using Bucket = Repo::MyBucket;

private Q_SLOTS:

    void testCalculateExtentSize()
    {
        QCOMPARE(Bucket::calculateExtentSize(0), 0);
        QCOMPARE(Bucket::calculateExtentSize(1), 0);
        QCOMPARE(Bucket::calculateExtentSize(ItemRepositoryBucketSize - Bucket::AdditionalSpacePerItem), 0);
        QCOMPARE(Bucket::calculateExtentSize(ItemRepositoryBucketSize - 1), 1);
        QCOMPARE(Bucket::calculateExtentSize(ItemRepositoryBucketSize), 1);
        QCOMPARE(Bucket::calculateExtentSize(ItemRepositoryBucketSize * 2), 1);
        QCOMPARE(Bucket::calculateExtentSize(Bucket::DataSize), 1); // 2 buckets
        QCOMPARE(Bucket::calculateExtentSize(Bucket::DataSize * 2), 2); // 3 buckets
        QCOMPARE(Bucket::calculateExtentSize(Bucket::DataSize * 3), 3); // 4 buckets
    }
    void testBasic()
    {
        QMutex mutex;
        Repo repository("bucketTestDummy", &mutex); // needed for delete
        Bucket bucket;
        bucket.initialize(0);
        TestItemPtr item(createItem(5, ItemRepositoryBucketSize / 2));
        auto index = bucket.index(TestItemRequest(*item), item->itemSize());
        QCOMPARE_EQ(bucket.findIndex(*item), index);
        bucket.deleteItem(index, item->hash(), repository);
        QCOMPARE_EQ(bucket.findIndex(*item), 0);
    }

    void testClashes()
    {
        QMutex mutex;
        Repo repository("bucketTestDummy", &mutex); // needed for delete
        Bucket bucket;
        bucket.initialize(0);
        TestItemPtr item1(createItem(1, ItemRepositoryBucketSize / 2));
        auto index1 = bucket.index(TestItemRequest(*item1, true), item1->itemSize());
        TestItemPtr item2(createItem(1, ItemRepositoryBucketSize / 2 - 6));
        auto index2 = bucket.index(TestItemRequest(*item2, true), item2->itemSize());
        QCOMPARE_EQ(bucket.m_objectMap[0], 0);
        QCOMPARE_EQ(bucket.m_objectMap[1], bucket.AdditionalSpacePerItem);
        QVERIFY(std::all_of(bucket.m_objectMap + 2, bucket.m_objectMap + Bucket::ObjectMapSize, [](const auto i) {
            return i == 0;
        }));
        QCOMPARE_EQ(bucket.findIndex(TestItemRequest(*item1, true)), index1);
        QCOMPARE_EQ(bucket.findIndex(TestItemRequest(*item2, true)), index2);

        bucket.deleteItem(index1, item1->hash(), repository);
        QCOMPARE_EQ(bucket.findIndex(TestItemRequest(*item2, true)), index2);
        QCOMPARE_EQ(bucket.findIndex(TestItemRequest(*item1, true)), 0);
    }

    void testStoreLoad(){
        Bucket mainbucket; // id 1
        Bucket extentBucket1; // id 2
        Bucket extentBucket2; // id 3
        QFile *f  = new QFile(m_repositoryDir.path() + "/monsterbucket" );
        f->open(QFile::ReadWrite);
        mainbucket.initialize(0);
        mainbucket.setNextBucketForHash(5, 2);

        extentBucket1.initialize(0);
        extentBucket1.setNextBucketForHash(6,2);
        extentBucket1.store(f,0);


        extentBucket2.initialize(0);

        std::unique_ptr<BucketId[]> ne1 = extentBucket1.takeNextBucketHash();
        BucketId *stored1 = new BucketId[Bucket::NextBucketHashSize];
        std::copy_n(ne1.get(), Bucket::NextBucketHashSize, stored1);
        std::unique_ptr<BucketId[]> ne2 = extentBucket2.takeNextBucketHash();
        BucketId *stored2 = new BucketId[Bucket::NextBucketHashSize];
        std::copy_n(ne2.get(), Bucket::NextBucketHashSize, stored2);
        std::vector<std::unique_ptr<BucketId[]>> v;
        v.emplace_back(std::move(ne1));
        v.emplace_back(std::move(ne2));

        Bucket monsterMain;
        monsterMain.initialize(2);

        monsterMain.store(f, Bucket::DataSize);

        {
            Bucket newMonsterMain;
            f->seek(Bucket::DataSize);
            {
                QByteArray data = f->read(3 * Bucket::DataSize);
                newMonsterMain.initializeFromMap(data.data());
                newMonsterMain.prepareChange();
            }
        }

        f->seek(0);
        {
            Bucket loadedBucket;
            QByteArray arr = f->read(Bucket::DataSize);
            extentBucket1.initializeFromMap(arr.data());
            extentBucket1.prepareChange();
        }
    }

    void testCanAllocate()
    {
        QMutex mutex;
        ItemRepository<TestItem, TestItemRequest> repository(QStringLiteral("TestItemRepository"), &mutex);

        Bucket bucket;
        bucket.initialize(0);
        TestItem* item = createItem(1, ItemRepositoryBucketSize / 2 - 2);
        QVERIFY(bucket.isEmpty());
        QVERIFY(bucket.canAllocateItem(item->itemSize()));
        auto index1 = bucket.index(TestItemRequest(*item), item->itemSize());
        QVERIFY(index1 > 0);

        TestItem* item2 = createItem(2, ItemRepositoryBucketSize / 2 - 2);
        QCOMPARE_GT(bucket.m_available, item2->itemSize()); // Check we'll insert into free space
        QVERIFY(bucket.canAllocateItem(item2->itemSize()));
        auto index2 = bucket.index(TestItemRequest(*item2), item2->itemSize());
        QVERIFY(index2 > 0);

        bucket.deleteItem(index1, item->hash(), repository);
        QVERIFY(!bucket.isEmpty());

        TestItem* item3 = createItem(3, ItemRepositoryBucketSize / 5);
        QVERIFY(bucket.canAllocateItem(item3->itemSize()));
        QCOMPARE_LT(bucket.m_available, item3->itemSize()); // Check we'll insert into freed item
        auto index3 = bucket.index(TestItemRequest(*item3), item3->itemSize());
        QVERIFY(index3 > 0);
        QVERIFY(!bucket.isEmpty());

        TestItem* item4 = createItem(4, ItemRepositoryBucketSize / 5);
        QCOMPARE_LT(bucket.m_available, item4->itemSize());
        QVERIFY(bucket.canAllocateItem(item4->itemSize()));
        auto index4 = bucket.index(TestItemRequest(*item4), item4->itemSize());
        QVERIFY(index4 > 0);
        QVERIFY(!bucket.canAllocateItem(ItemRepositoryBucketSize / 3));

        bucket.deleteItem(index2, item2->hash(), repository);
        QVERIFY(!bucket.isEmpty());
        bucket.deleteItem(index3, item3->hash(), repository);
        QVERIFY(!bucket.isEmpty());
        bucket.deleteItem(index4, item4->hash(), repository);
        QVERIFY(bucket.isEmpty());

        Bucket MonsertBucket;
        MonsertBucket.initialize(2);
        QVERIFY(MonsertBucket.isEmpty());
        TestItem* monsterItem = createItem(1, Bucket::DataSize * 2);
        auto monsertIndex = MonsertBucket.index(TestItemRequest(*monsterItem), monsterItem->itemSize());
        QVERIFY(!MonsertBucket.isEmpty());
        QVERIFY(!MonsertBucket.canAllocateItem(5));
        MonsertBucket.deleteItem(monsertIndex, monsterItem->hash(), repository);
        QVERIFY(MonsertBucket.isEmpty());
    }
};

#include "test_itemrepositorybucket.moc"

QTEST_MAIN(TestItemRepository)
